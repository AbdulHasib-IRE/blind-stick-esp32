// ---------------------------------------------------------------- helpers
static void loop_task(void *) { setup(); for (;;) loop(); }
static void boot() {
  nvs_load();
  spawn(gps_task, nullptr, 1, -1, "env");
  spawn(loop_task, nullptr, 1, 1, "loopTask");
}
static uint64_t ms(double m) { return (uint64_t)(m * 1000.0); }
static void advance(double m) { run_until(now_us + ms(m)); }
struct Pulse { uint64_t on, off; };
static std::vector<Pulse> pulses(uint64_t from, uint64_t to = UINT64_MAX) {
  std::vector<Pulse> v;
  uint64_t on = 0; bool high = false;
  for (auto &e : W.buzzer) {
    if (e.level && !high) { on = e.t_us; high = true; }
    else if (!e.level && high) { high = false; if (on >= from && on <= to) v.push_back({on, e.t_us}); }
  }
  if (high && on >= from && on <= to) v.push_back({on, now_us});
  return v;
}
static double first_on_ms(uint64_t from) {           // ms from `from` to the first rising edge, -1 if none
  for (auto &e : W.buzzer) if (e.level && e.t_us >= from) return (e.t_us - from) / 1000.0;
  return -1;
}
static int server_count(const char *type) { int n = 0; for (auto &r : SRV.rows) if (r.type == type) n++; return n; }
static const ServerEvent *server_last(const char *type) { const ServerEvent *p = nullptr; for (auto &r : SRV.rows) if (r.type == type) p = &r; return p; }
static double truth_s() { return (double)W.epoch0 + now_us / 1e6; }
static bool in_buffer(const char *type) { for (int i = 0; i < waitingCount; i++) if (!strcmp(waiting[i].type, type)) return true; return false; }

static int smoke() {
  boot();
  advance(8000);
  W.obst_cm = 25;
  uint64_t t0 = now_us;
  advance(3000);
  printf("first on after obstacle: %.1f ms\n", first_on_ms(t0));
  W.obst_cm = -1;
  advance(5000);
  for (auto &s : W.serial) printf("serial: %s\n", s.c_str());
  printf("buzzer edges %zu, posts ok %ld fail %ld, server rows %zu, scans %ld\n", W.buzzer.size(), W.post_ok, W.post_fail, SRV.rows.size(), W.scans);
  for (auto &r : SRV.rows) printf("  row %s %s dt=%.2f pos=%d\n", r.uid.c_str(), r.type.c_str(), r.t_recv_s - r.t_event_s, r.has_pos);
  for (auto &p : pulses(0)) printf("  pulse on %.1f ms len %.1f ms\n", p.on / 1000.0, (p.off - p.on) / 1000.0);
  printf("last body: %s\n", SRV.last_body.c_str());
  printf("S.cm %.1f S.mm %d tofOk %d fix %d clockOk %d voiceOk %d cfg v%d\n", S.cm, S.mm, S.tofOk, S.hasFix, S.clockOk, S.voiceOk, S.cfg.version);
  return 0;
}


// ---------------------------------------------------------------- E1: scripted behaviour checks
static void result(const char *id, bool pass, const char *fmt, ...) {
  char b[400];
  va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
  printf("CHECK,%s,%s,%s\n", id, pass ? "PASS" : "FAIL", b);
}
static double med(std::vector<double> v) { if (v.empty()) return -1; std::sort(v.begin(), v.end()); return v[v.size() / 2]; }
struct Pat { double on, period; int n; };
static Pat pattern(uint64_t from, uint64_t to) {
  auto p = pulses(from, to);
  std::vector<double> on, per;
  for (size_t i = 0; i < p.size(); i++) { on.push_back((p[i].off - p[i].on) / 1000.0); if (i) per.push_back((p[i].on - p[i - 1].on) / 1000.0); }
  return {med(on), med(per), (int)p.size()};
}
static bool near(double a, double b, double tol) { return fabs(a - b) <= tol; }
static void press_sos(double hold_ms) { W.sos_down = true; advance(hold_ms); W.sos_down = false; }
static void press_time(double hold_ms) { W.time_down = true; advance(hold_ms); W.time_down = false; }
// time until the output follows the fire rhythm (100 ms on, 180 ms period) after `from`
static double fire_audible_ms(uint64_t from) {
  auto p = pulses(from);
  for (size_t i = 0; i + 2 < p.size(); i++) {
    double on0 = (p[i].off - p[i].on) / 1000.0, on1 = (p[i + 1].off - p[i + 1].on) / 1000.0;
    double per0 = (p[i + 1].on - p[i].on) / 1000.0, per1 = (p[i + 2].on - p[i + 1].on) / 1000.0;
    if (near(on0, 100, 30) && near(on1, 100, 30) && near(per0, 180, 30) && near(per1, 180, 30)) return (p[i].on - from) / 1000.0;
  }
  return -1;
}

static int e1(const std::string &c, int phase) {
  const double TOL = 40;   // ms: one 10 ms pass, the 25 ms echo wait, ADC and ToF reads
  if (c == "C01") {
    boot(); advance(10000);
    auto p = pulses(0, ms(3000));
    bool ok = p.size() == 1 && p[0].on < ms(1000) && near((p[0].off - p[0].on) / 1000.0, 100, TOL) && server_count("boot") == 1;
    result("C01", ok, "ready beep at %.0f ms for %.0f ms; boot event stored %.1f s after power-on", p.empty() ? -1 : p[0].on / 1000.0, p.empty() ? -1 : (p[0].off - p[0].on) / 1000.0, server_last("boot") ? server_last("boot")->t_recv_s - W.epoch0 : -1);
  } else if (c == "C02") {
    W.tof_present = false; boot(); advance(12000);
    Pat a = pattern(0, ms(4000));
    bool ok1 = a.n == 3 && near(a.on, 600, TOL) && server_count("tof_lost") == 1 && !S.tofOk && !SRV.last_tof_ok;
    W.tof_present = true; uint64_t t1 = now_us; advance(15000);
    double rec = first_on_ms(t1);
    result("C02", ok1 && S.tofOk && rec > 0 && rec <= 10500, "fault code %d x %.0f ms; event tof_lost stored; sensor accepted again %.1f s after it returned", a.n, a.on, rec / 1000.0);
  } else if (c == "C03") {
    boot(); advance(10000); uint64_t t0 = now_us; W.obst_cm = 30; advance(4000);
    double lat = first_on_ms(t0); const ServerEvent *e = server_last("obstacle");
    result("C03", lat > 0 && lat <= 350 && e && e->has_pos && SRV.last_hazard == 2, "first beep %.0f ms after the obstacle appeared; event stored with position %.2f s later", lat, e ? e->t_recv_s - e->t_event_s : -1);
  } else if (c == "C04") {
    boot(); advance(10000); W.obst_cm = 35; advance(1000); uint64_t a = now_us; advance(9000); Pat far = pattern(a, now_us);
    W.obst_cm = 10; advance(1000); uint64_t b = now_us; advance(9000); Pat nearp = pattern(b, now_us);
    result("C04", near(far.period, 635, TOL) && near(nearp.period, 310, TOL) && near(far.on, 100, TOL), "period %.0f ms at 35 cm (rule 635) and %.0f ms at 10 cm (rule 310); on time %.0f ms", far.period, nearp.period, far.on);
  } else if (c == "C05") {
    boot(); advance(10000); W.obst_cm = 30; advance(3000); W.obst_cm = -1; uint64_t t1 = now_us; advance(4000);
    uint64_t lastoff = 0; for (auto &x : W.buzzer) if (!x.level) lastoff = x.t_us;
    double last = lastoff > t1 ? (lastoff - t1) / 1000.0 : 0; bool silent = buzzer_level() == 0 && pulses(t1 + ms(600)).empty();
    result("C05", last <= 600 && silent && !S.obstacle, "output silent %.0f ms after the path cleared and stayed silent", last);
  } else if (c == "C06" || c == "C07") {
    boot(); advance(10000); uint64_t t0 = now_us;
    if (c == "C06") W.ground_mm = 400; else W.ground_none = true;
    advance(6000); double lat = first_on_ms(t0); Pat p = pattern(t0, now_us);
    bool ok = lat > 0 && lat <= 300 && near(p.on, 600, TOL) && near(p.period, 750, TOL) && server_count("drop") == 1;
    if (c == "C07") ok = ok && SRV.last_mm == -1;
    result(c.c_str(), ok, "first pulse after %.0f ms; pulses %.0f ms every %.0f ms; drop event stored%s", lat, p.on, p.period, c == "C07" ? "; no ground value sent" : "");
  } else if (c == "C08") {
    boot(); advance(10000); uint64_t t0 = now_us; W.flame = true; advance(5000);
    double lat = first_on_ms(t0); Pat p = pattern(t0, now_us);
    result("C08", lat > 0 && lat <= 450 && near(p.on, 100, TOL) && near(p.period, 180, TOL) && server_count("fire") == 1, "first beep after %.0f ms; %.0f ms on every %.0f ms; fire event stored", lat, p.on, p.period);
  } else if (c == "C09") {
    boot(); advance(10000); uint64_t t0 = now_us; W.wet = true; advance(9000);
    double lat = first_on_ms(t0); auto p = pulses(t0);
    std::vector<double> on, gap2, cyc;
    for (size_t i = 0; i + 2 < p.size(); i += 2) { on.push_back((p[i].off - p[i].on) / 1000.0); gap2.push_back((p[i + 1].on - p[i].on) / 1000.0); cyc.push_back((p[i + 2].on - p[i].on) / 1000.0); }
    result("C09", lat > 0 && lat <= 650 && near(med(on), 120, TOL) && near(med(gap2), 240, TOL) && near(med(cyc), 1500, TOL) && server_count("water") == 1, "first beep after %.0f ms; two %.0f ms beeps %.0f ms apart every %.0f ms", lat, med(on), med(gap2), med(cyc));
  } else if (c == "C10") {
    boot(); advance(10000);
    int seq[7]; int k = 0;
    W.obst_cm = 30; W.wet = true; advance(2000); seq[k++] = S.hazard;
    W.ground_mm = 400; advance(2000); seq[k++] = S.hazard;
    W.flame = true; advance(2000); seq[k++] = S.hazard;
    W.flame = false; advance(2000); seq[k++] = S.hazard;
    W.ground_mm = 120; advance(2000); seq[k++] = S.hazard;
    W.obst_cm = -1; advance(2000); seq[k++] = S.hazard;
    W.wet = false; advance(2000); seq[k++] = S.hazard;
    int want[7] = {HZ_OBSTACLE, HZ_DROP, HZ_FIRE, HZ_DROP, HZ_OBSTACLE, HZ_WATER, HZ_NONE};
    bool ok = true; for (int i = 0; i < 7; i++) ok = ok && seq[i] == want[i];
    result("C10", ok, "reported hazard sequence %d %d %d %d %d %d %d (2 obstacle, 3 drop, 4 fire, 1 water, 0 none)", seq[0], seq[1], seq[2], seq[3], seq[4], seq[5], seq[6]);
  } else if (c == "C11") {
    boot(); advance(10000); W.obst_cm = 20; advance(3000); W.flame = true; advance(3000); W.flame = false; W.obst_cm = -1; advance(2000); press_sos(200); advance(4000);
    bool same = W.buzzer.size() == W.motor.size();
    for (size_t i = 0; same && i < W.buzzer.size(); i++) same = W.buzzer[i].t_us == W.motor[i].t_us && W.buzzer[i].level == W.motor[i].level;
    result("C11", same && W.buzzer.size() > 20, "%zu buzzer edges and %zu motor edges, identical in time", W.buzzer.size(), W.motor.size());
  } else if (c == "C12") {
    boot(); advance(10000); uint64_t t0 = now_us; double truth = truth_s(); press_sos(200); advance(8000);
    auto p = pulses(t0); const ServerEvent *e = server_last("sos");
    bool ok = p.size() == 4 && (p[0].on - t0) <= ms(80) && near((p[0].off - p[0].on) / 1000.0, 800, TOL) && near((p[1].off - p[1].on) / 1000.0, 100, TOL) && e && e->has_pos && fabs(e->t_event_s - truth) <= 1.5;
    result("C12", ok, "heard code %.0f ms after the press; stored on the server after %.2f s; delivery code (3 short beeps) at %.2f s", p.empty() ? -1 : (p[0].on - t0) / 1000.0, e ? e->t_recv_s - truth : -1, p.size() > 1 ? (p[1].on - t0) / 1e6 : -1);
  } else if (c == "C13") {
    boot(); advance(10000); W.ap_visible = false; advance(5000); uint64_t t0 = now_us; double truth = truth_s(); press_sos(200); advance(120000);
    int before = server_count("sos"); bool held = in_buffer("sos"); size_t np = pulses(t0).size();
    W.ap_visible = true; uint64_t t1 = now_us; advance(20000);
    const ServerEvent *e = server_last("sos"); size_t np2 = pulses(t1).size();
    result("C13", before == 0 && held && np == 1 && e && fabs(e->t_event_s - truth) <= 5.0 && np2 == 3, "held in memory for 120 s without Wi-Fi; stored %.1f s after the link returned; server time of the press off by %.1f s; delivery code then sounded", e ? e->t_recv_s - (W.epoch0 + t1 / 1e6) : -1, e ? e->t_event_s - truth : -99);
  } else if (c == "C14") {
    boot(); advance(10000); press_sos(200); advance(8000); uint64_t t1 = now_us; SRV.command("help_coming"); advance(10000);
    auto p = pulses(t1); bool voice = false; for (auto &v : W.voice) if (v.first >= t1 && v.second == 81) voice = true;
    bool ok = p.size() == 3 && near((p[0].off - p[0].on) / 1000.0, 150, TOL) && near((p[2].off - p[2].on) / 1000.0, 700, TOL) && voice;
    result("C14", ok, "answer code (2 short, 1 long) %.2f s after the family pressed the button; voice track 81 played", p.empty() ? -1 : (p[0].on - t1) / 1e6);
  } else if (c == "C15" || c == "C16") {
    boot(); advance(10000); uint64_t t1 = now_us; SRV.command("ring"); uint32_t id = SRV.queue_mode ? SRV.cmd_last : SRV.cmd_id; advance(12000);
    Pat p = pattern(t1, now_us); uint64_t t2 = now_us; advance(30000);
    if (c == "C15") result("C15", p.n == 8 && near(p.on, 400, TOL) && near(p.period, 600, 2 * TOL), "%d beeps of %.0f ms every %.0f ms, starting %.2f s after the request", p.n, p.on, p.period, first_on_ms(t1) / 1000.0);
    else result("C16", pulses(t2).empty() && !SRV.has_cmd && SRV.cmdq.empty() && SRV.last_cmd_done == id, "no repeat in the next 30 s; the stick reported command %u as done and the server cleared it", SRV.last_cmd_done);
  } else if (c == "C17") {
    if (phase == 1) {
      boot(); advance(10000); W.obst_cm = 50; advance(3000); size_t before = pulses(ms(10000)).size();
      SRV.set_cfg(60, 300, 600, 20); uint64_t t1 = now_us; advance(8000);
      result("C17a", before == 0 && S.cfg.obstacleCm == 60 && S.cfg.dropMm == 300 && W.volume_set == 20 && !pulses(t1).empty() && W.nvs.count("cfg"), "limit 40 to 60 cm applied %.1f s after saving; an object at 50 cm then warned; volume set to %d; stored in flash", first_on_ms(t1) / 1000.0, W.volume_set);
    } else {
      W.ap_visible = false; boot(); advance(8000); int lim = S.cfg.obstacleCm; uint64_t t1 = now_us; W.obst_cm = 50; advance(3000);
      result("C17b", lim == 60 && !pulses(t1).empty(), "after a restart without any network the limit is %d cm and an object at 50 cm warns", lim);
    }
  } else if (c == "C18") {
    boot(); advance(10000); uint64_t t0 = now_us; press_time(100); advance(5000);
    time_t loc = W.epoch0 + (time_t)(t0 / 1000000ULL) + 6 * 3600; struct tm g; gmtime_r(&loc, &g);
    int h12 = g.tm_hour % 12; if (!h12) h12 = 12;
    int want[4] = {1, 2 + h12 - 1, g.tm_min == 0 ? 14 : 15 + g.tm_min, g.tm_hour < 12 ? 75 : 76};
    std::vector<std::pair<uint64_t, int>> v; for (auto &x : W.voice) if (x.first >= t0) v.push_back(x);
    bool ok = v.size() == 4; for (int i = 0; ok && i < 4; i++) ok = v[i].second == want[i];
    double g1 = ok ? (v[1].first - v[0].first) / 1000.0 : -1, g3 = ok ? (v[3].first - v[2].first) / 1000.0 : -1;
    result("C18", ok && near(g1, 700, 20) && near(g3, 800, 20), "tracks %d %d %d %d for local time %02d:%02d (expected %d %d %d %d); spacing %.0f, %.0f ms", v.size() > 0 ? v[0].second : -1, v.size() > 1 ? v[1].second : -1, v.size() > 2 ? v[2].second : -1, v.size() > 3 ? v[3].second : -1, g.tm_hour, g.tm_min, want[0], want[1], want[2], want[3], g1, g3);
  } else if (c == "C19") {
    W.mp3_present = false; boot(); advance(10000); uint64_t t0 = now_us; press_time(100); advance(3000);
    Pat p = pattern(t0, now_us);
    result("C19", p.n == 2 && near(p.on, 300, TOL) && W.voice.empty() && !SRV.last_voice_ok, "without the player the time button gives %d beeps of %.0f ms; the server sees voice_ok false", p.n, p.on);
  } else if (c == "C20") {
    boot(); advance(10000); uint64_t t0 = now_us; press_sos(20); advance(3000); int a = server_count("sos"); size_t pa = pulses(t0).size();
    press_sos(60); advance(3000); int b = server_count("sos");
    result("C20", a == 0 && pa == 0 && b == 1, "a 20 ms contact gave %d events, a 60 ms press gave %d", a, b - a);
  } else if (c == "C21") {
    boot(); advance(10000);
    for (int i = 0; i < 30; i++) { W.obst_cm = 30; advance(1000); W.obst_cm = -1; advance(1000); }
    advance(5000); int n = server_count("obstacle");
    result("C21", n >= 6 && n <= 7, "30 obstacle episodes in 60 s gave %d stored events (at most one per 10 s per kind)", n);
  } else if (c == "C22") {
    boot(); advance(10000); W.ap_visible = false; advance(4000); press_sos(200); advance(1000);
    int made = 1;
    for (int r = 0; r < 11; r++) {
      W.wet = true; advance(2000); W.wet = false; advance(500);
      W.obst_cm = 30; advance(2000); W.obst_cm = -1; advance(500);
      W.ground_mm = 400; advance(2000); W.ground_mm = 120; advance(500);
      W.flame = true; advance(2000); W.flame = false; advance(500);
      made += 4;
    }
    advance(12000);
    int held = waitingCount; bool sos = in_buffer("sos"); long qf = W.qfail[1];
    W.ap_visible = true; advance(30000);
    result("C22", held == 24 && sos && server_count("sos") == 1 && waitingCount == 0, "%d events raised without Wi-Fi; buffer held %d, the SOS among them; after reconnection the SOS and %zu other events were stored; queue refusals %ld", made, held, SRV.rows.size() - 2, qf);
  } else if (c == "C23") {
    boot(); advance(10000); uint64_t t0 = now_us; W.tof_i2c_fail = true; advance(5000);
    Pat p = pattern(t0, now_us); double lat = first_on_ms(t0); bool lost = !S.tofOk && !S.drop && server_count("tof_lost") == 1;
    W.tof_i2c_fail = false; uint64_t t1 = now_us; advance(12000);
    result("C23", lost && p.n == 3 && near(p.on, 600, TOL) && lat <= 1200 && S.tofOk, "fault code %.0f ms after the bus failed; event stored; sensor back in service %.1f s after the bus recovered", lat, first_on_ms(t1) / 1000.0);
  } else if (c == "C24") {
    W.gps_fix = false; boot(); advance(10000); W.obst_cm = 30; advance(3000); W.obst_cm = -1;
    const ServerEvent *e = server_last("obstacle"); bool nopos = e && !e->has_pos && !SRV.last_has_pos;
    W.gps_fix = true; advance(8000); bool pos = SRV.last_has_pos && SRV.last_age <= 2;
    W.gps_on = false; advance(40000); double age = SRV.last_age;
    result("C24", nopos && pos && age >= 35, "no fix: event and telemetry carry no position; with a fix the age is under 2 s; 40 s after the module went silent the age sent is %.0f s", age);
  } else if (c == "C25") {
    SRV.key = "another-key-0123456789"; boot(); advance(120000);
    double lastgap = 0; size_t n = W.attempt_times.size();
    if (n > 2) lastgap = (W.attempt_times[n - 1] - W.attempt_times[n - 2]) / 1e6;
    result("C25", SRV.posts_ok == 0 && SRV.posts_rejected > 3 && waitingCount >= 1 && near(lastgap, 15, 1.0), "server refused %ld posts; the boot event stayed in the buffer; retry interval settled at %.1f s", SRV.posts_rejected, lastgap);
  } else if (c == "C26") {
    if (phase == 1) {
      boot(); advance(10000);
      W.wet = true; advance(3000); W.wet = false; advance(1500); W.obst_cm = 30; advance(3000); W.obst_cm = -1; advance(1500);
      W.ground_mm = 400; advance(3000); W.ground_mm = 120; advance(1500); W.flame = true; advance(3000); W.flame = false; advance(1500);
      std::string seq; for (auto &v : W.voice) { char b[8]; snprintf(b, sizeof b, "%d ", v.second); seq += b; }
      result("C26a", seq == "77 78 79 80 ", "81 files on the card: spoken warnings played as tracks %s", seq.c_str());
    } else {
      W.mp3_tracks = 76; boot(); advance(10000); W.obst_cm = 30; advance(3000);
      result("C26b", W.voice.empty() && !pulses(ms(10000)).empty(), "76 files on the card: no spoken warning, beeps unchanged");
    }
  } else if (c == "C27") {
    boot(); advance(10000); W.p_reply_loss = 1.0; uint64_t t0 = now_us; press_sos(200); advance(4000); W.p_reply_loss = 0; advance(30000);
    size_t np = pulses(t0).size();
    result("C27", server_count("sos") == 1 && SRV.dup_rows == 0 && W.post_fail >= 1 && np == 4, "reply lost after the server had stored the SOS; the stick sent it again; the server holds %d SOS row; one delivery code", server_count("sos"));
  } else if (c == "C28") {
    millis_offset = 0xFFFFFFFFu - 20000u; boot(); advance(15000); uint64_t t0 = now_us; W.obst_cm = 20; advance(15000);
    auto p = pulses(t0); double maxper = 0; for (size_t i = 1; i < p.size(); i++) maxper = std::max(maxper, (p[i].on - p[i - 1].on) / 1000.0);
    W.obst_cm = -1; advance(2000); uint64_t t1 = now_us; double truth = truth_s(); press_sos(200); advance(8000);
    const ServerEvent *e = server_last("sos");
    result("C28", p.size() > 30 && maxper <= 440 + TOL && e && fabs(e->t_event_s - truth) <= 1.5 && millis() < 100000u, "32-bit millisecond counter wrapped during an obstacle warning: longest beep period %.0f ms (rule 440); an SOS after the wrap was stored with a time error of %.1f s", maxper, e ? e->t_event_s - truth : -99);
  } else if (c == "C29") {
    W.rtc_present = false; W.ap_visible = false; boot(); advance(10000); uint64_t t0 = now_us; press_time(100); advance(3000);
    Pat p = pattern(t0, now_us); size_t v0 = W.voice.size();
    W.ap_visible = true; advance(15000); press_time(100); advance(5000);
    result("C29", p.n == 2 && near(p.on, 300, TOL) && v0 == 0 && W.voice.size() == 4, "no clock module and no network: 'time unknown' code; after the network time arrived the time was spoken (%zu tracks)", W.voice.size());
  } else if (c == "C30") {
    W.rtc_lost_power = true; boot(); advance(1500); bool c0 = S.clockOk; advance(15000);
    result("C30", !c0 && S.clockOk && !W.rtc_lost_power && SRV.last_clock_ok, "clock module had lost power: flagged at start, set from network time, reported as valid");
  } else if (c == "C31") {
    boot(); advance(10000); uint64_t t1 = now_us; SRV.command("ring"); advance(100);
    while (first_on_ms(t1) < 0 && now_us < t1 + ms(10000)) advance(10);
    advance(300); uint64_t t0 = now_us; W.flame = true; advance(8000);
    double a = fire_audible_ms(t0);
    result("C31", a >= 0 && a <= 1000, "fire started 300 ms into the 'find the stick' code: fire rhythm audible after %.0f ms", a);
  } else if (c == "C32") {
    W.ntp_blocked = true; boot(); advance(15000); uint64_t t0 = now_us; press_sos(200); advance(30000);
    const ServerEvent *e = server_last("sos");
    result("C32", e != nullptr, "network time blocked, clock module valid: %ld posts attempted; SOS %s", W.post_attempts, e ? "stored" : "not delivered in 30 s");
  } else if (c == "C33") {
    if (phase == 1) { boot(); advance(8000); printf("CHECK,C33a,INFO,dry reference %d learned at a dry start\n", S.soilDry); }
    else {
      W.wet = true; boot(); advance(10000); bool w1 = S.water; W.wet = false; advance(10000); bool w2 = S.water; W.wet = true; advance(10000); bool w3 = S.water;
      result("C33", w1 && !w2 && w3, "switched on with the tip in water: water reported %s while wet, %s after drying, %s when wet again", w1 ? "yes" : "no", w2 ? "yes" : "no", w3 ? "yes" : "no");
    }
  } else if (c == "C34") {
    boot(); advance(10000); press_sos(200); advance(8000); uint64_t t1 = now_us;
    SRV.command("help_coming"); advance(1000); SRV.command("ring"); advance(20000);
    bool help = false; for (auto &v : W.voice) if (v.first >= t1 && v.second == 81) help = true;
    auto p = pulses(t1); int longb = 0, ringb = 0;
    for (auto &x : p) { double on = (x.off - x.on) / 1000.0; if (near(on, 700, TOL)) longb++; if (near(on, 400, TOL)) ringb++; }
    result("C34", help && longb == 1 && ringb == 8, "family answered the SOS and asked the stick to beep 1 s later: answer code %s, find-the-stick code %s", longb ? "sounded" : "never sounded", ringb == 8 ? "sounded" : "did not sound");
  } else if (c == "C35") {
    boot(); advance(10000); uint64_t t0 = now_us; W.us_present = false; advance(15000);
    Pat p = pattern(t0, now_us); bool ev = server_count("us_lost") >= 1;
    W.obst_cm = 30; advance(3000);
    result("C35", ev && p.n == 3 && near(p.on, 600, TOL) && SRV.has_us_ok && !SRV.last_us_ok, "ultrasonic module disconnected: %s; server %s", p.n ? "fault code sounded" : "no signal to the user", ev ? "received the event" : "shows 'Clear'");
  } else if (c == "C36") {
    if (phase == 1) { boot(); advance(10000); W.ap_visible = false; advance(4000); double truth = truth_s(); press_sos(200); advance(20000); printf("CHECK,C36a,INFO,SOS pressed without Wi-Fi at %.0f then power removed\n", truth); FILE *f = fopen("/tmp/c36_truth.txt", "w"); fprintf(f, "%.3f\n", truth); fclose(f); }
    else {
      double truth = 0; FILE *f = fopen("/tmp/c36_truth.txt", "r"); if (f) { if (fscanf(f, "%lf", &truth) != 1) truth = 0; fclose(f); }
      W.epoch0 += 90; boot(); advance(30000);
      const ServerEvent *e = server_last("sos");
      result("C36", e && fabs(e->t_event_s - truth) <= 5.0, "restart 90 s later with Wi-Fi: SOS %s (server time of the press off by %.1f s)", e ? "stored" : "lost", e ? e->t_event_s - truth : 0.0);
    }
  } else { fprintf(stderr, "unknown check %s\n", c.c_str()); return 2; }
  return 0;
}


// ---------------------------------------------------------------- Monte Carlo experiments
static double U(double a, double b) { return a + (b - a) * uniform(rng_misc); }
static double expo(double mean) { double u = uniform(rng_misc); if (u < 1e-12) u = 1e-12; return -mean * log(u); }
static void set_net(int cond) {
  W.ap_visible = true; W.server_up = true; W.rtt_med_ms = 300; W.rtt_sigma = 0.35;
  if (cond == 1) { W.rtt_med_ms = 1500; W.rtt_sigma = 0.5; }
  if (cond == 2) W.server_up = false;
  if (cond == 3) W.ap_visible = false;
}
static void hazard_on(int k) { if (k == 1) W.wet = true; else if (k == 2) W.obst_cm = 30; else if (k == 3) W.ground_mm = 400; else W.flame = true; }
static void hazard_off(int k) { if (k == 1) W.wet = false; else if (k == 2) W.obst_cm = -1; else if (k == 3) W.ground_mm = 120; else W.flame = false; }
static void wait_silent() { for (int i = 0; i < 400 && (buzzer_level() || S.hazard != HZ_NONE); i++) advance(50); advance(300); }

// E2: time from the start of a hazard to the first output edge, per network condition
static int e2(const char *build, uint64_t seed, int trials) {
  boot(); advance(12000);
  for (int cond = 0; cond < 4; cond++) {
    set_net(cond); advance(20000);
    for (int k = 1; k <= 4; k++) {
      for (int i = 0; i < trials; i++) {
        wait_silent(); advance(U(2000, 5000));
        // no beep code may be in progress (delivery codes of earlier events)
        for (int g = 0; g < 100 && buzzer_level(); g++) advance(50);
        uint64_t t0 = now_us; hazard_on(k); advance(cond >= 1 ? 16000 : 3000);
        double lat = first_on_ms(t0);
        printf("E2,%s,%llu,%d,%d,%.3f\n", build, (unsigned long long)seed, cond, k, lat);
        hazard_off(k);
      }
    }
  }
  return 0;
}

// E3a: minimum duration of a hazard that produces a warning (debounce); E3b: spurious echoes; E3c: approach to a wall
static int e3(const char *build, uint64_t seed, int trials) {
  boot(); advance(12000);
  const double durs[] = {20, 40, 60, 80, 100, 150, 200, 250, 300, 400, 500, 700};
  for (int k = 1; k <= 4; k++) for (double d : durs) {
    int hit = 0;
    for (int i = 0; i < trials; i++) {
      wait_silent(); advance(U(300, 900));
      uint64_t t0 = now_us; hazard_on(k); advance(d); hazard_off(k); advance(900);
      if (first_on_ms(t0) >= 0) hit++;
    }
    printf("E3A,%s,%llu,%d,%.0f,%d,%d\n", build, (unsigned long long)seed, k, d, hit, trials);
  }
  const double pg[] = {0.002, 0.005, 0.01, 0.02, 0.05};
  for (double p : pg) {
    wait_silent(); W.us_p_ghost = p; uint64_t t0 = now_us; size_t r0 = W.raised.size(); advance(1800000);
    size_t episodes = 0; uint64_t last = 0;
    for (auto &x : pulses(t0)) { if (x.on - last > 1000000ULL) episodes++; last = x.off; }
    size_t ev = 0; for (size_t i = r0; i < W.raised.size(); i++) if (W.raised[i].second == "obstacle") ev++;
    printf("E3B,%s,%llu,%.3f,%zu,%zu\n", build, (unsigned long long)seed, p, episodes, ev);
    W.us_p_ghost = 0;
  }
  const double speeds[] = {0.6, 1.0, 1.4}, pm[] = {0.0, 0.1, 0.3};
  const int limits[] = {40, 80, 120};
  for (int lim : limits) {
    SRV.set_cfg(lim, 200, 600, 25); advance(9000);
    for (double v : speeds) for (double p : pm) for (int i = 0; i < trials; i++) {
      wait_silent(); W.us_p_miss = p; advance(U(200, 700));
      uint64_t t0 = now_us; double d0 = 300;
      W.obst_fn = [t0, d0, v](uint64_t t) { double d = d0 - v * 100.0 * (t - t0) / 1e6; return d < 3 ? 3.0 : d; };
      advance((d0 - 3) / (v * 100.0) * 1000.0 + 600);
      double lat = first_on_ms(t0); double dist = lat < 0 ? -999 : d0 - v * 100.0 * lat / 1000.0;
      double tin = (d0 - lim) / (v * 100.0) * 1000.0;        // time at which the object enters the warning zone
      printf("E3C,%s,%llu,%d,%.1f,%.1f,%.1f,%.2f\n", build, (unsigned long long)seed, lim, v, p, lat < 0 ? -1.0 : lat - tin, dist);
      W.obst_fn = nullptr; W.obst_cm = -1; W.us_p_miss = 0;
    }
  }
  return 0;
}

// E4: event delivery over a session with link outages
static int e4(const char *build, uint64_t seed, double outage_mean_s, double hours, double reply_loss) {
  boot(); advance(12000); W.p_reply_loss = reply_loss;
  uint64_t end = now_us + ms(hours * 3600e3);
  uint64_t next_link = now_us + ms(expo(600) * 1000), next_haz = now_us + ms(expo(180) * 1000), next_sos = now_us + ms(expo(1800) * 1000);
  uint64_t haz_end = 0; int haz_kind = 0; uint64_t sos_end = 0; int sos_presses = 0; int maxwait = 0;
  while (now_us < end) {
    uint64_t t = std::min(std::min(next_link, next_haz), next_sos);
    if (haz_kind && haz_end < t) t = haz_end;
    if (sos_end && sos_end < t) t = sos_end;
    if (t > end) t = end;
    run_until(t);
    if (waitingCount > maxwait) maxwait = waitingCount;
    if (haz_kind && now_us >= haz_end) { hazard_off(haz_kind); haz_kind = 0; }
    if (sos_end && now_us >= sos_end) { W.sos_down = false; sos_end = 0; }
    if (now_us >= next_link) { W.ap_visible = !W.ap_visible; next_link = now_us + ms((W.ap_visible ? expo(600) : expo(outage_mean_s)) * 1000); }
    if (now_us >= next_haz) { if (!haz_kind) { haz_kind = 1 + (int)(uniform(rng_misc) * 4); if (haz_kind > 4) haz_kind = 4; hazard_on(haz_kind); haz_end = now_us + ms(U(2000, 5000)); } next_haz = now_us + ms(expo(180) * 1000); }
    if (now_us >= next_sos) { W.sos_down = true; sos_end = now_us + ms(250); sos_presses++; next_sos = now_us + ms(expo(1800) * 1000); }
  }
  if (haz_kind) hazard_off(haz_kind);
  W.sos_down = false; W.ap_visible = true; W.p_reply_loss = 0; advance(120000);     // final reconnection
  size_t raised = W.raised.size(), sos_r = 0; for (auto &r : W.raised) if (r.second == "sos") sos_r++;
  std::set<std::string> got; size_t sos_d = 0; std::vector<double> delay;
  for (auto &r : SRV.rows) { if (got.insert(r.uid).second) { if (r.type == "sos") sos_d++; size_t dash = r.uid.rfind('-'); int n = atoi(r.uid.c_str() + dash + 1); if (n >= 1 && (size_t)n <= W.raised.size()) delay.push_back(r.t_recv_s - ((double)W.epoch0 + W.raised[n - 1].first / 1e6)); } }
  std::sort(delay.begin(), delay.end());
  double med_d = delay.empty() ? -1 : delay[delay.size() / 2], p95 = delay.empty() ? -1 : delay[(size_t)(delay.size() * 0.95)], mx = delay.empty() ? -1 : delay.back();
  printf("E4,%s,%llu,%.0f,%.2f,%zu,%zu,%zu,%zu,%zu,%.2f,%.2f,%.2f,%ld,%ld,%d\n", build, (unsigned long long)seed, outage_mean_s, reply_loss, raised, got.size(), sos_r, sos_d, SRV.rows.size() - got.size(), med_d, p95, mx, W.qfail[1], W.post_attempts, maxwait);
  return 0;
}

// E5a: a hazard that starts while a beep code is playing; E5b: timing of the SOS exchange
static double rhythm_ms(int k, uint64_t from) {
  auto p = pulses(from);
  for (size_t i = 0; i + 2 < p.size(); i++) {
    double on0 = (p[i].off - p[i].on) / 1000.0, on1 = (p[i + 1].off - p[i + 1].on) / 1000.0, per0 = (p[i + 1].on - p[i].on) / 1000.0, per1 = (p[i + 2].on - p[i + 1].on) / 1000.0;
    bool ok = false;
    if (k == 4) ok = near(on0, 100, 30) && near(on1, 100, 30) && near(per0, 180, 30) && near(per1, 180, 30);
    if (k == 3) ok = near(on0, 600, 40) && near(per0, 750, 40);
    if (k == 2) ok = near(on0, 100, 30) && near(on1, 100, 30) && near(per0, 440, 40) && near(per1, 440, 40);
    if (ok) return (p[i].on - from) / 1000.0;
  }
  return -1;
}
static int e5(const char *build, uint64_t seed, int trials) {
  boot(); advance(12000);
  for (int code = 0; code < 2; code++) for (int k = 2; k <= 4; k++) for (int i = 0; i < trials; i++) {
    wait_silent(); advance(U(3500, 6000));
    uint64_t t1 = now_us; double len;
    if (code == 0) { SRV.command("ring"); len = 4600; } else { W.tof_i2c_fail = true; len = 2400; }
    for (int g = 0; g < 1200 && first_on_ms(t1) < 0; g++) advance(10);
    if (code == 1) W.tof_i2c_fail = false;
    advance(U(0, len - 300));
    uint64_t t0 = now_us; if (k == 2) W.obst_cm = 20; else hazard_on(k);
    advance(9000);
    printf("E5A,%s,%llu,%d,%d,%.1f\n", build, (unsigned long long)seed, code, k, rhythm_ms(k, t0));
    hazard_off(k); advance(12000);
  }
  for (int cond = 0; cond < 2; cond++) { set_net(cond); advance(15000);
    for (int i = 0; i < trials; i++) {
      wait_silent(); advance(U(3000, 6000));
      uint64_t t0 = now_us; double truth = truth_s(); size_t n0 = SRV.rows.size(); press_sos(200); advance(14000);
      auto p = pulses(t0); double heard = p.empty() ? -1 : (p[0].on - t0) / 1000.0, sent = p.size() > 1 ? (p[1].on - t0) / 1000.0 : -1;
      double stored = -1; for (size_t j = n0; j < SRV.rows.size(); j++) if (SRV.rows[j].type == "sos") { stored = (SRV.rows[j].t_recv_s - truth) * 1000.0; break; }
      uint64_t t1 = now_us; SRV.command("help_coming"); advance(14000);
      auto q = pulses(t1); double help = q.empty() ? -1 : (q[0].on - t1) / 1000.0;
      printf("E5B,%s,%llu,%d,%.1f,%.1f,%.1f,%.1f\n", build, (unsigned long long)seed, cond, heard, stored, sent, help);
    }
  }
  return 0;
}

// E6: long run across the rollover of the 32-bit millisecond counter
static int e6(const char *build, uint64_t seed, double days) {
  millis_offset = 0xFFFFFFFFu - (uint32_t)(days * 0.5 * 86400e3);
  boot(); advance(12000);
  uint64_t end = now_us + ms(days * 86400e3);
  uint64_t next_link = now_us + ms(expo(1800) * 1000), next_haz = now_us + ms(expo(120) * 1000), next_sos = now_us + ms(expo(43200) * 1000), next_cmd = now_us + ms(expo(3600) * 1000);
  uint64_t haz_end = 0, haz_start = 0; int haz_kind = 0; uint64_t sos_end = 0; int cmds = 0; double worst_lat = 0; int missed = 0, probes = 0; int maxwait = 0;
  while (now_us < end) {
    uint64_t t = std::min(std::min(next_link, next_haz), std::min(next_sos, next_cmd));
    if (haz_kind && haz_end < t) t = haz_end;
    if (sos_end && sos_end < t) t = sos_end;
    if (t > end) t = end;
    run_until(t);
    if (waitingCount > maxwait) maxwait = waitingCount;
    if (haz_kind && now_us >= haz_end) { double lat = first_on_ms(haz_start); probes++; if (lat < 0) missed++; else if (lat > worst_lat) worst_lat = lat; hazard_off(haz_kind); haz_kind = 0; W.buzzer.clear(); W.motor.clear(); W.voice.clear(); }
    if (sos_end && now_us >= sos_end) { W.sos_down = false; sos_end = 0; }
    if (now_us >= next_link) { W.ap_visible = !W.ap_visible; next_link = now_us + ms((W.ap_visible ? expo(1800) : expo(300)) * 1000); }
    if (now_us >= next_haz) { if (!haz_kind && !buzzer_level() && S.hazard == HZ_NONE) { haz_kind = 1 + (int)(uniform(rng_misc) * 4); if (haz_kind > 4) haz_kind = 4; hazard_on(haz_kind); haz_start = now_us; haz_end = now_us + ms(U(6000, 9000)); } next_haz = now_us + ms(expo(120) * 1000); }
    if (now_us >= next_sos) { W.sos_down = true; sos_end = now_us + ms(250); next_sos = now_us + ms(expo(43200) * 1000); }
    if (now_us >= next_cmd) { if (W.ap_visible) { SRV.command("ring"); cmds++; } next_cmd = now_us + ms(expo(3600) * 1000); }
  }
  if (haz_kind) hazard_off(haz_kind);
  W.sos_down = false; W.ap_visible = true; advance(180000);
  size_t sos_r = 0; for (auto &r : W.raised) if (r.second == "sos") sos_r++;
  std::set<std::string> got; size_t sos_d = 0; for (auto &r : SRV.rows) if (got.insert(r.uid).second && r.type == "sos") sos_d++;
  W.buzzer.clear(); uint64_t t0 = now_us; W.obst_cm = 30; advance(3000); double probe = first_on_ms(t0); W.obst_cm = -1; advance(2000);
  printf("E6,%s,%llu,%.1f,%u,%zu,%zu,%zu,%zu,%d,%d,%.1f,%ld,%ld,%ld,%.1f,%d\n", build, (unsigned long long)seed, days, millis(), W.raised.size(), got.size(), sos_r, sos_d, probes, missed, worst_lat, W.qfail[0], W.qfail[1], W.post_ok, probe, maxwait);
  return 0;
}

// E8: period of the protective loop, and time from power-on to the first protected pass
static int e8(const char *build, uint64_t seed) {
  boot(); advance(12000);
  const char *scene[] = {"clear", "obstacle_30cm", "obstacle_150cm"};
  for (int s = 0; s < 3; s++) {
    W.obst_cm = s == 0 ? -1 : s == 1 ? 30 : 150; advance(2000);
    W.loop_dt_us.clear(); W.last_loop_us = 0; W.log_loop = true; advance(120000); W.log_loop = false;
    std::vector<uint32_t> v = W.loop_dt_us; std::sort(v.begin(), v.end());
    double mean = 0; for (uint32_t x : v) mean += x; mean /= v.size();
    printf("E8,%s,%llu,%s,%zu,%.3f,%.3f,%.3f,%.3f,%.3f\n", build, (unsigned long long)seed, scene[s], v.size(), mean / 1000.0, v[v.size() / 2] / 1000.0, v[(size_t)(v.size() * 0.95)] / 1000.0, v[(size_t)(v.size() * 0.99)] / 1000.0, v.back() / 1000.0);
    for (size_t i = 0; i < W.loop_dt_us.size() && i < 3000 && s == 0 && seed == 1; i++) printf("E8T,%zu,%u\n", i, W.loop_dt_us[i]);
  }
  return 0;
}


// E9: the firmware on the bench talking to the project's own PHP server (real HTTP on this machine)
static std::string family_cmd;
static void family(const char *what) { std::string c = family_cmd + " " + what; int rc = system(c.c_str()); (void)rc; }
static int e9() {
  boot(); advance(12000);
  printf("{\n \"posts_ok_after_boot\": %ld,\n", W.post_ok);
  uint64_t t0 = now_us; W.obst_cm = 30; advance(3000); W.obst_cm = -1; advance(3000);
  printf(" \"obstacle_first_beep_ms\": %.1f,\n", first_on_ms(t0));
  wait_silent(); t0 = now_us; press_sos(200); advance(9000);
  auto p = pulses(t0);
  printf(" \"sos_pulses\": %zu, \"sos_heard_ms\": %.1f, \"sos_sent_code_ms\": %.1f,\n", p.size(), p.empty() ? -1 : (p[0].on - t0) / 1000.0, p.size() > 1 ? (p[1].on - t0) / 1000.0 : -1);
  uint64_t t1 = now_us; family("ack"); advance(12000);
  auto qv = pulses(t1); bool v81 = false; for (auto &v : W.voice) if (v.first >= t1 && v.second == 81) v81 = true;
  printf(" \"help_pulses\": %zu, \"help_long_ms\": %.1f, \"help_voice\": %s,\n", qv.size(), qv.size() == 3 ? (qv[2].off - qv[2].on) / 1000.0 : -1, v81 ? "true" : "false");
  uint64_t t2 = now_us; family("ack2ring"); advance(20000);
  auto r = pulses(t2); int ringb = 0, longb = 0; for (auto &x : r) { double on = (x.off - x.on) / 1000.0; if (near(on, 400, 40)) ringb++; if (near(on, 700, 40)) longb++; }
  printf(" \"two_commands_ring_beeps\": %d, \"two_commands_answer_beeps\": %d,\n", ringb, longb);
  family("limit60"); advance(9000);
  printf(" \"limit_after_settings\": %d, \"volume_set\": %d,\n", S.cfg.obstacleCm, W.volume_set);
  uint64_t t3 = now_us; W.obst_cm = 50; advance(3000); W.obst_cm = -1;
  printf(" \"warns_at_50cm\": %s,\n", pulses(t3).empty() ? "false" : "true");
  advance(3000); wait_silent(); W.us_present = false; advance(8000);
  printf(" \"posts_ok\": %ld, \"posts_failed\": %ld, \"buffer_left\": %d, \"events_raised\": %zu\n}\n", W.post_ok, W.post_fail, waitingCount, W.raised.size());
  return 0;
}
int main(int argc, char **argv) {
  std::string exp = argc > 1 ? argv[1] : "smoke";
  SRV.key = DEVICE_KEY;
  int phase = 1, trials = 20; uint64_t seed = 1; const char *build = "design"; double par = 0, hours = 6, loss = 0, days = 2;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--nvs" && i + 1 < argc) W.nvs_file = argv[++i];
    else if (a == "--phase" && i + 1 < argc) phase = atoi(argv[++i]);
    else if (a == "--seed" && i + 1 < argc) seed = strtoull(argv[++i], nullptr, 10);
    else if (a == "--trials" && i + 1 < argc) trials = atoi(argv[++i]);
    else if (a == "--build" && i + 1 < argc) build = argv[++i];
    else if (a == "--par" && i + 1 < argc) par = atof(argv[++i]);
    else if (a == "--hours" && i + 1 < argc) hours = atof(argv[++i]);
    else if (a == "--loss" && i + 1 < argc) loss = atof(argv[++i]);
    else if (a == "--days" && i + 1 < argc) days = atof(argv[++i]);
    else if (a == "--single") W.single_context = true;
    else if (a == "--queue") SRV.queue_mode = true;
    else if (a == "--nodedupe") SRV.dedupe = false;
    else if (a == "--scan" && i + 1 < argc) W.scan_ms = (uint32_t)atoi(argv[++i]);
    else if (a == "--tls" && i + 1 < argc) W.tls_ms = atof(argv[++i]);
    else if (a == "--adc" && i + 1 < argc) W.cost_adc_us = (uint32_t)atoi(argv[++i]);
    else if (a == "--real" && i + 2 < argc) { real_port = atoi(argv[++i]); real_key = argv[++i]; }
    else if (a == "--family" && i + 1 < argc) family_cmd = argv[++i];
  }
  seed_all(seed);
  if (exp == "smoke") return smoke();
  if (exp == "e1") return e1(argc > 2 ? argv[2] : "", phase);
  if (exp == "e2") return e2(build, seed, trials);
  if (exp == "e3") return e3(build, seed, trials);
  if (exp == "e4") return e4(build, seed, par, hours, loss);
  if (exp == "e5") return e5(build, seed, trials);
  if (exp == "e6") return e6(build, seed, days);
  if (exp == "e8") return e8(build, seed);
  if (exp == "e9") return e9();
  fprintf(stderr, "unknown experiment\n");
  return 2;
}
