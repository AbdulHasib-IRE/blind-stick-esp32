// Host stand-ins for the libraries the sketch uses. Behaviour and time-outs follow the
// library versions named in ../README_bench.md; every modelled delay is a parameter of World.
#pragma once
#include "Arduino.h"

// ---- Wi-Fi
#define WL_CONNECTED 3
#define WL_NO_SSID_AVAIL 1
#define WL_DISCONNECTED 6
#define WIFI_STA 1
class WiFiClass {
 public:
  void mode(int) {}
  int RSSI();
  String SSID();
  uint8_t status();
};
extern WiFiClass WiFi;
class WiFiMulti {
 public:
  bool addAP(const char *, const char * = nullptr) { return true; }
  uint8_t run(uint32_t connectTimeout = 5000);
};

// ---- HTTP
class NetworkClient {
 public:
  virtual ~NetworkClient() {}
  virtual bool secure() const { return false; }
};
class NetworkClientSecure : public NetworkClient {
 public:
  void useBuiltinCACertBundle() {}
  void setInsecure() {}
  bool secure() const override { return true; }
};
class HTTPClient {
  String reply_;
  std::string key_;
  bool secure_ = false;
  int connectTimeout_ = 5000, timeout_ = 5000;

 public:
  bool begin(NetworkClient &c, const char *url) { secure_ = c.secure(); (void)url; key_.clear(); return true; }
  void setReuse(bool) {}
  void setConnectTimeout(int ms) { connectTimeout_ = ms; }
  void setTimeout(int ms) { timeout_ = ms; }
  void addHeader(const char *name, const char *value) { if (!strcmp(name, "X-Device-Key")) key_ = value; }
  int POST(const String &body);
  String getString() { return reply_; }
  void end() {}
  static String errorToString(int code);
};

// ---- Preferences (NVS)
class Preferences {
 public:
  bool begin(const char *, bool = false) { return true; }
  size_t getBytesLength(const char *key);
  size_t getBytes(const char *key, void *buf, size_t len);
  size_t putBytes(const char *key, const void *buf, size_t len);
  int32_t getInt(const char *key, int32_t def = 0);
  size_t putInt(const char *key, int32_t v);
  bool remove(const char *key);
};

// ---- I2C
class TwoWire {
 public:
  bool begin(int = -1, int = -1) { return true; }
  void setTimeOut(uint16_t) {}
};
extern TwoWire Wire;

// ---- VL53L0X (Adafruit_VL53L0X 1.2.5 semantics)
class Adafruit_VL53L0X {
  uint8_t status_ = 0;
  uint64_t nextReady_ = 0;
  uint16_t period_ = 50;
  bool started_ = false;

 public:
  bool begin();
  bool startRangeContinuous(uint16_t period_ms = 50);
  bool isRangeComplete();
  uint16_t readRangeResult();
  uint8_t readRangeStatus() { return status_; }
};

// ---- DS3231 (RTClib interface)
class DateTime {
  int y, mo, d, h, mi, s;
  bool ok;

 public:
  DateTime() : y(2000), mo(1), d(1), h(0), mi(0), s(0), ok(false) {}
  DateTime(int Y, int M, int D, int H, int Mi, int S) : y(Y), mo(M), d(D), h(H), mi(Mi), s(S), ok(true) {}
  int hour() const { return h; }
  int minute() const { return mi; }
  int second() const { return s; }
  int year() const { return y; }
  int month() const { return mo; }
  int day() const { return d; }
  bool isValid() const { return ok; }
  uint32_t unixtime() const { struct tm g{}; g.tm_year = y - 1900; g.tm_mon = mo - 1; g.tm_mday = d; g.tm_hour = h; g.tm_min = mi; g.tm_sec = s; return (uint32_t)timegm(&g); }
};
class RTC_DS3231 {
 public:
  bool begin();
  bool lostPower();
  DateTime now();
  void adjust(const DateTime &dt);
};

// ---- DFPlayer Mini
class DFRobotDFPlayerMini {
 public:
  bool begin(Stream &, bool = true, bool = true);
  int readFileCounts();
  void volume(uint8_t v);
  void play(int track);
};
