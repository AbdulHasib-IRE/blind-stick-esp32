#include "bench_core.h"
#include "bench_devices.h"
#include <ucontext.h>
#include <stdarg.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 1
#include <ArduinoJson.h>

HardwareSerial Serial(0);
WiFiClass WiFi;
TwoWire Wire;

namespace bench {
uint64_t now_us = 0;
uint32_t millis_offset = 0;
World W;
ServerModel SRV;
std::mt19937_64 rng_sensor(1), rng_net(2), rng_misc(3);
int real_port = 0;                  // >0: POST goes to a real server on 127.0.0.1
std::string real_key;

struct Task {
  ucontext_t ctx;
  char *stack = nullptr;
  uint64_t wake = 0;
  int prio = 1, core = -1, id = 0;
  bool net = false, env = false, done = false;
  void (*fn)(void *) = nullptr;
  void *arg = nullptr;
};
static std::vector<Task *> tasks;
static ucontext_t main_ctx;
static Task *cur = nullptr;
static uint64_t core_busy_until[2] = {0, 0};
static int core_busy_prio[2] = {0, 0};
static const size_t STACK = 512 * 1024;

static void tramp() {
  cur->fn(cur->arg);
  cur->done = true;
  swapcontext(&cur->ctx, &main_ctx);
}
int spawn(void (*fn)(void *), void *arg, int prio, int core, const char *name, bool net) {
  Task *t = new Task;
  t->stack = (char *)malloc(STACK);
  t->fn = fn; t->arg = arg; t->prio = prio; t->core = core; t->net = net;
  t->env = !strcmp(name, "env");
  t->id = (int)tasks.size();
  t->wake = now_us;
  getcontext(&t->ctx);
  t->ctx.uc_stack.ss_sp = t->stack;
  t->ctx.uc_stack.ss_size = STACK;
  t->ctx.uc_link = &main_ctx;
  makecontext(&t->ctx, tramp, 0);
  tasks.push_back(t);
  return t->id;
}
static void yield_to_main() { swapcontext(&cur->ctx, &main_ctx); }
void sleep_us(uint64_t us) { cur->wake = now_us + us; yield_to_main(); }
void busy_us(uint64_t us) {
  if (cur->core >= 0) {
    core_busy_until[cur->core] = now_us + us;
    core_busy_prio[cur->core] = cur->prio;
  }
  cur->wake = now_us + us;
  yield_to_main();
}
void net_block_us(uint64_t us) {
  if (W.single_context) W.hold_until = std::max(W.hold_until, now_us + us);
  cur->wake = now_us + us;
  yield_to_main();
}
void tick_delay(uint32_t ticks) {
  cur->wake = ticks ? ((now_us / 1000ULL) + ticks) * 1000ULL : now_us;
  yield_to_main();
}
void run_until(uint64_t T) {
  for (;;) {
    Task *best = nullptr;
    for (Task *t : tasks) {
      if (t->done) continue;
      if (!best || t->wake < best->wake || (t->wake == best->wake && t->prio > best->prio)) best = t;
    }
    if (!best || best->wake > T) break;
    if (W.single_context && !best->net && !best->env && best->wake < W.hold_until) { best->wake = W.hold_until; continue; }
    if (best->core >= 0 && best->wake < core_busy_until[best->core] && best->prio < core_busy_prio[best->core]) {
      best->wake = core_busy_until[best->core];
      continue;
    }
    if (best->wake > now_us) now_us = best->wake;
    cur = best;
    swapcontext(&main_ctx, &best->ctx);
    cur = nullptr;
  }
  if (T > now_us) now_us = T;
}

double uniform(std::mt19937_64 &g) { return (g() >> 11) * (1.0 / 9007199254740992.0); }
double gauss(std::mt19937_64 &g) {
  double u1 = uniform(g), u2 = uniform(g);
  if (u1 < 1e-300) u1 = 1e-300;
  return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}
void seed_all(uint64_t seed) {
  rng_sensor.seed(seed * 7919ULL + 11);
  rng_net.seed(seed * 104729ULL + 23);
  rng_misc.seed(seed * 1299709ULL + 37);
}
void reset_outputs() {
  W.buzzer.clear(); W.motor.clear(); W.voice.clear(); W.serial.clear(); W.post_log.clear();
}
uint32_t rand32() { return (uint32_t)rng_misc(); }

// ------------------------------------------------------------------ GPIO, ADC, ultrasonic
static int lvl_buzzer = 0, lvl_motor = 0;
int buzzer_level() { return lvl_buzzer; }
void gpio_write(uint8_t pin, uint8_t v) {
  if (pin == 23) {
    if (W.log_loop) { if (W.last_loop_us) W.loop_dt_us.push_back((uint32_t)(now_us - W.last_loop_us)); W.last_loop_us = now_us; }
    if (v != lvl_buzzer) { lvl_buzzer = v; W.buzzer.push_back({now_us, v}); }
  }
  else if (pin == 19) { if (v != lvl_motor) { lvl_motor = v; W.motor.push_back({now_us, v}); } }
}
int gpio_read(uint8_t pin) {
  if (pin == 25) return W.sos_down ? LOW : HIGH;
  if (pin == 4) return W.time_down ? LOW : HIGH;
  if (pin == 18) return now_us < W.echo_high_until ? HIGH : LOW;
  return HIGH;
}
int adc_read(uint8_t pin) {
  busy_us(W.cost_adc_us);
  double v = 0;
  if (pin == 34) v = W.flame ? 40 : 4060;            // module DO: low with a flame
  else if (pin == 35) v = W.wet ? W.soil_wet : W.soil_dry;
  v += W.adc_sigma * gauss(rng_sensor);
  if (v < 0) v = 0;
  if (v > 4095) v = 4095;
  return (int)lround(v);
}
unsigned long pulse_in(uint8_t, uint8_t, unsigned long timeout_us) {
  if (!W.us_present) { W.echo_high_until = 0; busy_us(timeout_us); return 0; }   // echo line never rises
  double d = W.obst_fn ? W.obst_fn(now_us) : W.obst_cm;
  double r = uniform(rng_sensor);
  if (r < W.us_p_miss) d = -1;
  else if (r < W.us_p_miss + W.us_p_ghost) d = 3 + 32 * uniform(rng_sensor);   // spurious short echo
  if (d < 2 || d > 400) { W.echo_high_until = now_us + 450 + 38000; busy_us(timeout_us); return 0; }   // no echo: line stays high for 38 ms
  double cm = d + W.us_sigma_cm * gauss(rng_sensor);
  if (cm < 2) cm = 2;
  double us = cm * 2.0 / 0.0343;
  double total = 450.0 + us;                           // burst + echo rise, then echo width
  if (total > (double)timeout_us) { busy_us(timeout_us); return 0; }
  busy_us((uint64_t)total);
  return (unsigned long)us;
}

// ------------------------------------------------------------------ clock
time_t sys_time() {
  if (W.ntp_started && !W.ntp_blocked && W.ntp_valid_at == UINT64_MAX && W.sta_connected && W.server_up) W.ntp_valid_at = now_us + (uint64_t)W.ntp_ms * 1000ULL;
  if (now_us >= W.ntp_valid_at) return W.epoch0 + (time_t)(now_us / 1000000ULL);
  return (time_t)(now_us / 1000000ULL);
}
void config_time(long tz) { W.tz = tz; W.ntp_started = true; }
struct tm *local_time(const time_t *t, struct tm *out) { time_t x = *t + W.tz; return gmtime_r(&x, out); }
void serial_line(const char *s) { if (W.serial.size() < 5000) W.serial.push_back(s); }

// ------------------------------------------------------------------ GPS byte stream
static std::deque<uint8_t> gps_rx;
static size_t gps_cap = 256;
void gps_feed(const char *sentence) {
  for (const char *p = sentence; *p; ++p) {
    if (gps_rx.size() >= gps_cap) { W.gps_overflow++; break; }
    gps_rx.push_back((uint8_t)*p);
  }
}
static void nmea(const char *payload) {
  unsigned char cs = 0;
  for (const char *p = payload; *p; ++p) cs ^= (unsigned char)*p;
  char line[160];
  snprintf(line, sizeof line, "$%s*%02X\r\n", payload, cs);
  gps_feed(line);
}
void gps_task(void *) {
  for (;;) {
    if (W.gps_on) {
      time_t t = W.epoch0 + (time_t)(now_us / 1000000ULL);
      struct tm g;
      gmtime_r(&t, &g);
      char p[140];
      if (W.gps_fix) {
        double la = fabs(W.lat), lo = fabs(W.lng);
        int lad = (int)la, lod = (int)lo;
        double lam = (la - lad) * 60, lom = (lo - lod) * 60;
        snprintf(p, sizeof p, "GPGGA,%02d%02d%02d.00,%02d%08.5f,%c,%03d%08.5f,%c,1,08,1.1,9.0,M,-54.0,M,,", g.tm_hour, g.tm_min, g.tm_sec, lad, lam, W.lat >= 0 ? 'N' : 'S', lod, lom, W.lng >= 0 ? 'E' : 'W');
        nmea(p);
        snprintf(p, sizeof p, "GPRMC,%02d%02d%02d.00,A,%02d%08.5f,%c,%03d%08.5f,%c,%.2f,12.0,%02d%02d%02d,,,A", g.tm_hour, g.tm_min, g.tm_sec, lad, lam, W.lat >= 0 ? 'N' : 'S', lod, lom, W.lng >= 0 ? 'E' : 'W', W.speed_kmh / 1.852, g.tm_mday, g.tm_mon + 1, (g.tm_year + 1900) % 100);
        nmea(p);
      } else {
        snprintf(p, sizeof p, "GPGGA,%02d%02d%02d.00,,,,,0,00,99.99,,,,,,", g.tm_hour, g.tm_min, g.tm_sec);
        nmea(p);
        snprintf(p, sizeof p, "GPRMC,%02d%02d%02d.00,V,,,,,,,%02d%02d%02d,,,N", g.tm_hour, g.tm_min, g.tm_sec, g.tm_mday, g.tm_mon + 1, (g.tm_year + 1900) % 100);
        nmea(p);
      }
    }
    sleep_us(1000000);
  }
}

// ------------------------------------------------------------------ NVS
void nvs_load() {
  if (W.nvs_file.empty()) return;
  FILE *f = fopen(W.nvs_file.c_str(), "rb");
  if (!f) return;
  char key[32];
  unsigned n;
  while (fscanf(f, "%31s %u ", key, &n) == 2) {
    std::vector<uint8_t> v(n);
    for (unsigned i = 0; i < n; i++) { unsigned b; if (fscanf(f, "%02x", &b) != 1) break; v[i] = (uint8_t)b; }
    W.nvs[key] = v;
  }
  fclose(f);
}
void nvs_save() {
  if (W.nvs_file.empty()) return;
  FILE *f = fopen(W.nvs_file.c_str(), "wb");
  if (!f) return;
  for (auto &kv : W.nvs) {
    fprintf(f, "%s %u ", kv.first.c_str(), (unsigned)kv.second.size());
    for (uint8_t b : kv.second) fprintf(f, "%02x", b);
    fprintf(f, "\n");
  }
  fclose(f);
}

// ------------------------------------------------------------------ server model
static bool allowed_type(const char *t) {
  static const char *ok[] = {"sos", "fire", "drop", "obstacle", "water", "tof_lost", "boot", "us_lost"};
  for (const char *o : ok) if (!strcmp(t, o)) return true;
  return false;
}
std::string ServerModel::handle(const std::string &body, const std::string &key_hdr, int &code) {
  if (key_hdr != key) { posts_rejected++; code = 401; return "{\"error\":\"Wrong device key\"}"; }
  JsonDocument d;
  if (deserializeJson(d, body)) { posts_rejected++; code = 400; return "{\"error\":\"Bad JSON\"}"; }
  posts_ok++;
  code = 200;
  last_body = body;
  double now_s = (double)W.epoch0 + now_us / 1e6;
  last_seen_s = now_s;
  last_cm = d["cm"].is<float>() ? d["cm"].as<double>() : -1;
  last_mm = d["mm"].is<int>() ? d["mm"].as<int>() : -1;
  last_hazard = d["hazard"] | 0;
  last_tof_ok = d["tof_ok"] | false;
  last_clock_ok = d["clock_ok"] | false;
  last_voice_ok = d["voice_ok"] | false;
  has_us_ok = d["us_ok"].is<bool>();
  last_us_ok = d["us_ok"] | true;
  JsonObjectConst g = d["gps"];
  last_has_pos = g["lat"].is<double>() && g["lng"].is<double>();
  last_lat = g["lat"] | 0.0;
  last_lng = g["lng"] | 0.0;
  last_age = g["age"] | -1.0;
  last_sats = g["sats"] | -1;
  std::string stored = "[";
  int n = 0;
  for (JsonObjectConst e : d["events"].as<JsonArrayConst>()) {
    if (n >= 20) break;
    n++;
    const char *type = e["type"] | "";
    const char *id = e["id"] | "";
    size_t idl = strlen(id);
    if (!allowed_type(type) || idl < 1 || idl > 40) continue;
    double ago = e["ago"] | 0.0;
    bool pos = e["lat"].is<double>();
    if (dedupe) {
      if (uids.insert(id).second) rows.push_back({id, type, now_s - ago, now_s, pos});
    } else {
      if (!uids.insert(id).second) dup_rows++;
      rows.push_back({id, type, now_s - ago, now_s, pos});
    }
    if (stored.size() > 1) stored += ",";
    stored += "\"" + std::string(id) + "\"";
  }
  stored += "]";
  uint32_t done = d["cmd_done"] | 0u;
  last_cmd_done = done;
  if (has_cmd && (cmd_id <= done || now_s - cmd_t > 120)) has_cmd = false;
  char buf[512];
  char cmd[96] = "null";
  if (queue_mode) {
    while (!cmdq.empty() && (cmdq.front().first <= done || now_s - cmdq.front().second.first > 120)) cmdq.pop_front();
    if (!cmdq.empty()) snprintf(cmd, sizeof cmd, "{\"id\":%u,\"do\":\"%s\"}", cmdq.front().first, cmdq.front().second.second.c_str());
  } else if (has_cmd) snprintf(cmd, sizeof cmd, "{\"id\":%u,\"do\":\"%s\"}", cmd_id, cmd_do.c_str());
  snprintf(buf, sizeof buf, ",\"cfg\":{\"obstacle_cm\":%d,\"drop_mm\":%d,\"water_delta\":%d,\"volume\":%d,\"version\":%d},\"cmd\":%s}", obstacle_cm, drop_mm, water_delta, volume, cfg_version, cmd);
  return "{\"ok\":true,\"stored\":" + stored + buf;
}
void ServerModel::command(const char *what) {
  double now_s = (double)W.epoch0 + now_us / 1e6;
  if (queue_mode) {
    uint32_t id = std::max((uint32_t)now_s, cmd_last + 1);
    cmd_last = id;
    cmdq.push_back({id, {now_s, what}});
    return;
  }
  has_cmd = true;
  cmd_id = (uint32_t)now_s;
  cmd_t = now_s;
  cmd_do = what;
}

// real server over a local socket (end-to-end checks with the project's own push.php)
static std::string real_post(const std::string &body, const std::string &key, int &code) {
  code = -1;
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return "";
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons((uint16_t)real_port);
  inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  if (connect(fd, (sockaddr *)&a, sizeof a) < 0) { close(fd); return ""; }
  char hdr[512];
  int hl = snprintf(hdr, sizeof hdr, "POST /push.php HTTP/1.1\r\nHost: 127.0.0.1\r\nContent-Type: application/json\r\nX-Device-Key: %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", key.c_str(), body.size());
  std::string req(hdr, hl);
  req += body;
  size_t off = 0;
  while (off < req.size()) { ssize_t w = write(fd, req.data() + off, req.size() - off); if (w <= 0) break; off += (size_t)w; }
  std::string resp;
  char b[4096];
  ssize_t r;
  while ((r = read(fd, b, sizeof b)) > 0) resp.append(b, (size_t)r);
  close(fd);
  if (resp.size() < 12) return "";
  code = atoi(resp.c_str() + 9);
  size_t p = resp.find("\r\n\r\n");
  return p == std::string::npos ? "" : resp.substr(p + 4);
}
}  // namespace bench

using namespace bench;

// ------------------------------------------------------------------ serial ports
size_t HardwareSerial::setRxBufferSize(size_t n) { if (port == 2) gps_cap = n; return n; }
int HardwareSerial::available() { return port == 2 ? (int)gps_rx.size() : 0; }
int HardwareSerial::read() {
  if (port != 2 || gps_rx.empty()) return -1;
  int c = gps_rx.front();
  gps_rx.pop_front();
  return c;
}
int HardwareSerial::printf(const char *fmt, ...) {
  char b[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  bench::serial_line(b);
  return n;
}

// ------------------------------------------------------------------ queues
struct BenchQueue { unsigned cap, item; int idx; std::deque<std::vector<uint8_t>> q; };
static int nqueues = 0;
QueueHandle_t xQueueCreate(unsigned length, unsigned itemSize) {
  BenchQueue *q = new BenchQueue{length, itemSize, nqueues++, {}};
  return q;
}
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t) {
  const uint8_t *p = (const uint8_t *)item;
  if (q->idx == 1) W.raised.push_back({now_us, std::string((const char *)p, strnlen((const char *)p, 10))});
  if (q->q.size() >= q->cap) { if (q->idx < 8) W.qfail[q->idx]++; return pdFALSE; }
  q->q.emplace_back(p, p + q->item);
  if (q->idx < 8 && (long)q->q.size() > W.qmax[q->idx]) W.qmax[q->idx] = (long)q->q.size();
  return pdTRUE;
}
BaseType_t xQueueReceive(QueueHandle_t q, void *out, TickType_t) {
  if (q->q.empty()) return pdFALSE;
  memcpy(out, q->q.front().data(), q->item);
  q->q.pop_front();
  return pdTRUE;
}

// ------------------------------------------------------------------ Wi-Fi and HTTP
int WiFiClass::RSSI() { return -62 + (int)lround(3 * gauss(rng_net)); }
String WiFiClass::SSID() { return String("bench-ap"); }
uint8_t WiFiClass::status() {
  if (!W.ap_visible) W.sta_connected = false;
  return W.sta_connected ? WL_CONNECTED : WL_DISCONNECTED;
}
uint8_t WiFiMulti::run(uint32_t connectTimeout) {
  if (WiFi.status() == WL_CONNECTED) return WL_CONNECTED;
  W.scans++;
  W.keepalive_open = false;
  net_block_us((uint64_t)W.scan_ms * 1000ULL);
  if (!W.ap_visible) return WL_NO_SSID_AVAIL;
  if (W.assoc_ms > connectTimeout) { net_block_us((uint64_t)connectTimeout * 1000ULL); return WL_DISCONNECTED; }
  net_block_us((uint64_t)W.assoc_ms * 1000ULL);
  if (!W.ap_visible) return WL_DISCONNECTED;
  W.sta_connected = true;
  return WL_CONNECTED;
}
String HTTPClient::errorToString(int code) { return code == -11 ? String("read Timeout") : String("connection refused"); }
int HTTPClient::POST(const String &body) {
  W.post_attempts++;
  W.attempt_times.push_back(now_us);
  uint64_t t0 = now_us;
  reply_ = "";
  if (WiFi.status() != WL_CONNECTED) { W.post_fail++; W.keepalive_open = false; net_block_us(50000); return -1; }
  if (!W.server_up) { W.post_fail++; W.keepalive_open = false; net_block_us((uint64_t)connectTimeout_ * 1000ULL); return -1; }
  double rtt = W.rtt_med_ms * exp(W.rtt_sigma * gauss(rng_net));
  double t = 0;
  if (!W.keepalive_open) { t += rtt; if (secure_) t += W.tls_ms + rtt; }
  if (uniform(rng_net) < W.p_req_loss) { W.post_fail++; W.keepalive_open = false; net_block_us((uint64_t)((t + timeout_) * 1000.0)); return -11; }
  t += rtt / 2;
  net_block_us((uint64_t)(t * 1000.0));
  int code = 0;
  std::string rep = real_port > 0 ? real_post(body.std(), real_key.empty() ? key_ : real_key, code) : SRV.handle(body.std(), key_, code);
  net_block_us((uint64_t)(W.srv_ms * 1000.0));
  if (!W.server_up || !W.ap_visible || uniform(rng_net) < W.p_reply_loss) { W.post_fail++; W.keepalive_open = false; net_block_us((uint64_t)timeout_ * 1000ULL); return -11; }
  net_block_us((uint64_t)(rtt / 2 * 1000.0));
  W.keepalive_open = true;
  reply_ = String(rep);
  if (code == 200) { W.post_ok++; W.post_log.push_back({t0, (uint32_t)((now_us - t0) / 1000ULL)}); } else W.post_fail++;
  return code;
}

// ------------------------------------------------------------------ NVS
size_t Preferences::getBytesLength(const char *key) { auto it = W.nvs.find(key); return it == W.nvs.end() ? 0 : it->second.size(); }
size_t Preferences::getBytes(const char *key, void *buf, size_t len) {
  auto it = W.nvs.find(key);
  if (it == W.nvs.end() || it->second.size() > len) return 0;
  memcpy(buf, it->second.data(), it->second.size());
  return it->second.size();
}
size_t Preferences::putBytes(const char *key, const void *buf, size_t len) {
  const uint8_t *p = (const uint8_t *)buf;
  W.nvs[key] = std::vector<uint8_t>(p, p + len);
  nvs_save();
  return len;
}

int32_t Preferences::getInt(const char *key, int32_t def) { auto it = W.nvs.find(key); if (it == W.nvs.end() || it->second.size() != 4) return def; int32_t v; memcpy(&v, it->second.data(), 4); return v; }
size_t Preferences::putInt(const char *key, int32_t v) { return putBytes(key, &v, 4); }
bool Preferences::remove(const char *key) { bool had = W.nvs.erase(key) > 0; nvs_save(); return had; }

// ------------------------------------------------------------------ VL53L0X
bool Adafruit_VL53L0X::begin() {
  if (!W.tof_present || W.tof_i2c_fail) { busy_us(2000); return false; }
  busy_us(W.cost_tof_init_us);
  return true;
}
bool Adafruit_VL53L0X::startRangeContinuous(uint16_t period_ms) {
  period_ = period_ms;
  nextReady_ = now_us + (uint64_t)period_ * 1000ULL;
  started_ = true;
  return true;
}
bool Adafruit_VL53L0X::isRangeComplete() {
  busy_us(W.cost_i2c_poll_us);
  if (!W.tof_present || W.tof_i2c_fail) return true;       // the driver reports "ready" on a bus error
  return now_us >= nextReady_;
}
uint16_t Adafruit_VL53L0X::readRangeResult() {
  busy_us(W.cost_tof_read_us);
  if (!W.tof_present || W.tof_i2c_fail || uniform(rng_sensor) < W.tof_p_i2c) { status_ = 255; return 0xFFFF; }
  while (nextReady_ <= now_us) nextReady_ += (uint64_t)period_ * 1000ULL;
  if (W.ground_none || W.ground_mm > 1200) { status_ = 4; return 0xFFFF; }   // phase fail: out of range
  if (uniform(rng_sensor) < W.tof_p_invalid) { status_ = 2; return 8190; }  // signal fail
  double mm = W.ground_mm + W.tof_sigma_mm * gauss(rng_sensor);
  if (mm < 0) mm = 0;
  status_ = 0;
  return (uint16_t)lround(mm);
}

// ------------------------------------------------------------------ DS3231
bool RTC_DS3231::begin() { busy_us(W.cost_rtc_us); return W.rtc_present; }
bool RTC_DS3231::lostPower() { busy_us(W.cost_rtc_us); return W.rtc_lost_power; }
DateTime RTC_DS3231::now() {
  busy_us(W.cost_rtc_us);
  time_t t = W.epoch0 + (time_t)(now_us / 1000000ULL) + 6 * 3600;   // the module keeps local time
  struct tm g;
  gmtime_r(&t, &g);
  return DateTime(g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec);
}
void RTC_DS3231::adjust(const DateTime &) { busy_us(W.cost_rtc_us); W.rtc_lost_power = false; }

// ------------------------------------------------------------------ DFPlayer
bool DFRobotDFPlayerMini::begin(Stream &, bool, bool) {
  sleep_us((uint64_t)(W.mp3_present ? W.cost_mp3_begin_ms : W.cost_mp3_begin_fail_ms) * 1000ULL);
  return W.mp3_present;
}
int DFRobotDFPlayerMini::readFileCounts() { sleep_us(100000); return W.mp3_present ? W.mp3_tracks : -1; }
void DFRobotDFPlayerMini::volume(uint8_t v) { busy_us(W.cost_mp3_cmd_us); W.volume_set = v; }
void DFRobotDFPlayerMini::play(int track) { busy_us(W.cost_mp3_cmd_us); W.voice.push_back({now_us, track}); }

namespace bench {
// used by firmware revisions that seed the system clock from the DS3231
void set_clock_from_rtc(time_t utc) { (void)utc; if (W.ntp_valid_at == UINT64_MAX) W.ntp_valid_at = now_us; }
}
