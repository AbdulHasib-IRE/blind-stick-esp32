// Host test bench for Blind_Stick.ino. The sketch is included unmodified (path given by -DSKETCH).
#include "bench_core.h"
#include "bench_devices.h"
#define ARDUINOJSON_ENABLE_ARDUINO_STRING 1
#include <ArduinoJson.h>
#include <TinyGPS++.h>
#include <sys/time.h>
#include <stdarg.h>
namespace bench { extern int real_port; extern std::string real_key; void set_clock_from_rtc(time_t utc); }
#define time(x) bench::sys_time()
#define localtime_r(a, b) bench::local_time(a, b)
#define settimeofday(tv, tz) bench::set_clock_from_rtc((tv)->tv_sec)
#include SKETCH
#undef time
#undef localtime_r
#undef settimeofday
using namespace bench;
#include "experiments.inc"
