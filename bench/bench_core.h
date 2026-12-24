// Virtual-time scheduler, world model, network model and server model for the host bench.
#pragma once
#include "Arduino.h"
#include <random>
#include <set>

namespace bench {

struct Edge { uint64_t t_us; uint8_t level; };

struct ServerEvent { std::string uid, type; double t_event_s, t_recv_s; bool has_pos; };

// Mirrors the protocol of push.php (key check, idempotent event store, settings, one command slot).
struct ServerModel {
  std::string key = "bench-device-key-0001";
  bool dedupe = true;                 // INSERT OR IGNORE on uid
  std::vector<ServerEvent> rows;
  std::set<std::string> uids;
  long posts_ok = 0, posts_rejected = 0, dup_rows = 0;
  int cfg_version = 1, obstacle_cm = 40, drop_mm = 200, water_delta = 600, volume = 25;
  bool has_cmd = false;
  uint32_t cmd_id = 0;
  double cmd_t = 0;
  std::string cmd_do;
  uint32_t last_cmd_done = 0;
  bool queue_mode = false;            // revised server: unique ids and a queue of commands
  std::deque<std::pair<uint32_t, std::pair<double, std::string>>> cmdq;
  uint32_t cmd_last = 0;
  bool last_us_ok = true; bool has_us_ok = false;
  double last_seen_s = -1;
  // last telemetry
  double last_cm = -2, last_age = -1;
  int last_mm = -2, last_hazard = 0;
  bool last_has_pos = false, last_tof_ok = false, last_clock_ok = false, last_voice_ok = false;
  double last_lat = 0, last_lng = 0;
  int last_sats = -1;
  std::string last_body;
  std::string handle(const std::string &body, const std::string &key_hdr, int &code);
  void command(const char *what);     // family presses "ring" or answers the SOS
  void set_cfg(int ob, int drop, int water, int vol) { obstacle_cm = ob; drop_mm = drop; water_delta = water; volume = vol; cfg_version++; }
};

struct World {
  // ---- scene
  double obst_cm = -1;                              // <0: nothing in range
  std::function<double(uint64_t)> obst_fn;          // optional time-varying distance
  double ground_mm = 120;
  bool ground_none = false;                         // hole deeper than the sensor range
  bool flame = false;
  bool wet = false;
  int soil_dry = 3900, soil_wet = 1500;
  bool sos_down = false, time_down = false;
  // ---- devices present
  bool tof_present = true, tof_i2c_fail = false, rtc_present = true, rtc_lost_power = false, mp3_present = true;
  int mp3_tracks = 81;
  // ---- sensor error processes
  double us_sigma_cm = 0.3, us_p_miss = 0.0, us_p_ghost = 0.0;
  double tof_sigma_mm = 3.0, tof_p_invalid = 0.0, tof_p_i2c = 0.0;
  double adc_sigma = 20.0, flame_p_glitch = 0.0, soil_p_glitch = 0.0;
  // ---- modelled execution costs (microseconds)
  uint32_t cost_adc_us = 60, cost_i2c_poll_us = 400, cost_tof_read_us = 1200, cost_tof_init_us = 400000;
  uint32_t cost_mp3_begin_ms = 1500, cost_mp3_begin_fail_ms = 2000, cost_mp3_cmd_us = 10000, cost_rtc_us = 800;
  // ---- Wi-Fi and server path
  bool ap_visible = true;            // a known access point is in range
  bool sta_connected = false;
  bool server_up = true;             // route to the server exists
  bool https = true;
  double rtt_med_ms = 300, rtt_sigma = 0.35;     // log-normal round trip
  double srv_ms = 8;                              // server processing time
  double tls_ms = 1500;                           // new TLS session
  double p_req_loss = 0, p_reply_loss = 0;
  uint32_t scan_ms = 2400, assoc_ms = 1500, ntp_ms = 1200;
  bool keepalive_open = false;
  // ---- GPS
  bool gps_on = true, gps_fix = true;
  double lat = 22.9006, lng = 89.5024, speed_kmh = 3.2;
  // ---- clock
  time_t epoch0 = 1798146000;        // wall clock at power-on (UTC seconds)
  bool ntp_started = false, ntp_blocked = false;
  uint64_t ntp_valid_at = UINT64_MAX;
  long tz = 0;
  // ---- outputs observed
  std::vector<Edge> buzzer, motor;
  std::vector<std::pair<uint64_t, int>> voice;   // time, track
  int volume_set = -1;
  std::vector<std::string> serial;
  long post_attempts = 0, post_ok = 0, post_fail = 0, scans = 0;
  std::vector<std::pair<uint64_t, uint32_t>> post_log;
  std::vector<uint64_t> attempt_times;
  std::vector<std::pair<uint64_t, std::string>> raised;   // events put on the event queue: time, kind
  bool log_loop = false; uint64_t last_loop_us = 0; std::vector<uint32_t> loop_dt_us;
  bool us_present = true;            // ultrasonic module answers
  uint64_t echo_high_until = 0;   // start time, duration ms (ok only)
  long gps_overflow = 0;
  std::map<std::string, std::vector<uint8_t>> nvs;
  std::string nvs_file;
  bool single_context = false;       // ablation: one thread of control
  uint64_t hold_until = 0;
  long qfail[8] = {0};
  long qmax[8] = {0};
};

extern World W;
extern ServerModel SRV;
extern std::mt19937_64 rng_sensor, rng_net, rng_misc;
void seed_all(uint64_t seed);
void run_until(uint64_t t_us);
void reset_outputs();
double uniform(std::mt19937_64 &g);
double gauss(std::mt19937_64 &g);
void gps_feed(const char *sentence);
void gps_task(void *);              // emits GGA + RMC once a second
int buzzer_level();
void nvs_load();
void nvs_save();
}  // namespace bench
