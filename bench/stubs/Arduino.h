// Host replacement for the Arduino-ESP32 core, used only to run the unmodified
// Blind_Stick.ino on a PC with a virtual clock. No hardware access.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <ctype.h>
#include <string>
#include <algorithm>
#include <functional>
#include <vector>
#include <deque>
#include <map>

typedef uint8_t byte;
typedef bool boolean;
#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define HEX 16
#define DEC 10
#define SERIAL_8N1 0x800001c
#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define RAD_TO_DEG 57.295779513082320876798154814105
#define radians(deg) ((deg) * DEG_TO_RAD)
#define degrees(rad) ((rad) * RAD_TO_DEG)
#define sq(x) ((x) * (x))
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
using std::max;
using std::min;

// ------------------------------------------------------------------ bench hooks
namespace bench {
extern uint64_t now_us;          // virtual time since power-on
extern uint32_t millis_offset;   // lets a run start close to the 32-bit rollover
void sleep_us(uint64_t us);      // blocked, other tasks run
void busy_us(uint64_t us);       // CPU-bound on the caller's core
void net_block_us(uint64_t us);  // waiting for the network
void tick_delay(uint32_t ticks); // FreeRTOS vTaskDelay
int spawn(void (*fn)(void *), void *arg, int prio, int core, const char *name, bool net = false);
void gpio_write(uint8_t pin, uint8_t v);
int gpio_read(uint8_t pin);
int adc_read(uint8_t pin);
unsigned long pulse_in(uint8_t pin, uint8_t state, unsigned long timeout_us);
uint32_t rand32();
time_t sys_time();               // <1.7e9 until NTP has synchronised
void config_time(long tz);
struct tm *local_time(const time_t *t, struct tm *out);
void serial_line(const char *s);
}  // namespace bench

inline uint32_t millis() { return (uint32_t)(bench::now_us / 1000ULL) + bench::millis_offset; }
inline unsigned long micros() { return (unsigned long)(uint32_t)(bench::now_us + (uint64_t)bench::millis_offset * 1000ULL); }
inline void delay(uint32_t ms) { bench::tick_delay(ms); }
inline void delayMicroseconds(uint32_t us) { bench::busy_us(us); }
inline void pinMode(uint8_t, uint8_t) {}
inline void digitalWrite(uint8_t pin, uint8_t v) { bench::gpio_write(pin, v); }
inline int digitalRead(uint8_t pin) { return bench::gpio_read(pin); }
inline int analogRead(uint8_t pin) { return bench::adc_read(pin); }
inline unsigned long pulseIn(uint8_t pin, uint8_t state, unsigned long timeout = 1000000UL) { return bench::pulse_in(pin, state, timeout); }
inline uint32_t esp_random() { return bench::rand32(); }
inline void configTime(long tz, int, const char *, const char * = nullptr) { bench::config_time(tz); }

// ------------------------------------------------------------------ String
class String {
  std::string s;

 public:
  String() {}
  String(const char *c) : s(c ? c : "") {}
  String(const std::string &x) : s(x) {}
  String(char c) : s(1, c) {}
  String(int v, int base = 10) { fromLong(v, base); }
  String(unsigned int v, int base = 10) { fromULong(v, base); }
  String(long v, int base = 10) { fromLong(v, base); }
  String(unsigned long v, int base = 10) { fromULong(v, base); }
  String(double v, int dec = 2) { char b[64]; snprintf(b, sizeof b, "%.*f", dec, v); s = b; }
  String(float v, int dec = 2) { char b[64]; snprintf(b, sizeof b, "%.*f", dec, (double)v); s = b; }
  String &operator=(const char *c) { s = c ? c : ""; return *this; }
  const char *c_str() const { return s.c_str(); }
  unsigned int length() const { return (unsigned)s.size(); }
  bool isEmpty() const { return s.empty(); }
  bool reserve(unsigned n) { s.reserve(n); return true; }
  bool concat(const char *c) { if (c) s += c; return true; }
  bool concat(char c) { s += c; return true; }
  bool concat(const String &o) { s += o.s; return true; }
  bool concat(const char *c, unsigned n) { s.append(c, n); return true; }
  String &operator+=(const String &o) { s += o.s; return *this; }
  String &operator+=(const char *c) { if (c) s += c; return *this; }
  String &operator+=(char c) { s += c; return *this; }
  char operator[](unsigned i) const { return s[i]; }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator==(const char *c) const { return c && s == c; }
  bool operator!=(const String &o) const { return s != o.s; }
  bool operator!=(const char *c) const { return !c || s != c; }
  friend String operator+(String a, const String &b) { a.s += b.s; return a; }
  friend String operator+(String a, const char *b) { if (b) a.s += b; return a; }
  friend String operator+(const char *a, const String &b) { String r(a); r.s += b.s; return r; }
  const std::string &std() const { return s; }

 private:
  void fromLong(long v, int base) { if (base == 16) { char b[32]; snprintf(b, sizeof b, "%lx", (unsigned long)v); s = b; } else s = std::to_string(v); }
  void fromULong(unsigned long v, int base) { if (base == 16) { char b[32]; snprintf(b, sizeof b, "%lx", v); s = b; } else s = std::to_string(v); }
};

// ------------------------------------------------------------------ Serial
class Stream {
 public:
  virtual ~Stream() {}
  virtual int available() { return 0; }
  virtual int read() { return -1; }
  virtual size_t write(uint8_t) { return 1; }
};
class HardwareSerial : public Stream {
  int port;

 public:
  explicit HardwareSerial(int p) : port(p) {}
  void begin(unsigned long, uint32_t = SERIAL_8N1, int = -1, int = -1) {}
  size_t setRxBufferSize(size_t n);
  int available() override;
  int read() override;
  void println(const char *c) { bench::serial_line(c); }
  void println(const String &c) { bench::serial_line(c.c_str()); }
  void print(const char *) {}
  int printf(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
};
extern HardwareSerial Serial;

// ------------------------------------------------------------------ FreeRTOS subset
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) ((void)(m))
#define portEXIT_CRITICAL(m) ((void)(m))
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(ms) ((uint32_t)(ms))
typedef uint32_t TickType_t;
typedef int BaseType_t;
typedef void *TaskHandle_t;
struct BenchQueue;
typedef BenchQueue *QueueHandle_t;
QueueHandle_t xQueueCreate(unsigned length, unsigned itemSize);
BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t wait);
BaseType_t xQueueReceive(QueueHandle_t q, void *out, TickType_t wait);
inline void vTaskDelay(TickType_t ticks) { bench::tick_delay(ticks); }
inline BaseType_t xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, uint32_t, void *arg, int prio, TaskHandle_t *, int core) {
  bench::spawn(fn, arg, prio, core, name, strcmp(name, "net") == 0);
  return pdTRUE;
}
