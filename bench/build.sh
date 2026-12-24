#!/bin/sh
# usage: build.sh <sketch.ino> <output>   (32-bit build: long and pointers are 32 bits, as on the ESP32)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
INC="-I$HERE/stubs -I$HERE -I$HERE/ext/ArduinoJson/src -I$HERE/ext/TinyGPSPlus/src"
mkdir -p "$HERE/out"
[ -f "$HERE/out/tinygps.o" ] || g++ -std=c++17 -O2 -w -m32 $INC -DARDUINO=10800 -c "$HERE/ext/TinyGPSPlus/src/TinyGPS++.cpp" -o "$HERE/out/tinygps.o"
[ "$HERE/out/core.o" -nt "$HERE/bench_core.cpp" ] && [ "$HERE/out/core.o" -nt "$HERE/bench_core.h" ] && [ "$HERE/out/core.o" -nt "$HERE/stubs/bench_devices.h" ] && [ "$HERE/out/core.o" -nt "$HERE/stubs/Arduino.h" ] || g++ -std=c++17 -O2 -w -m32 $INC -c "$HERE/bench_core.cpp" -o "$HERE/out/core.o"
g++ -std=c++17 -O2 -w -m32 $INC -DSKETCH="\"$1\"" $3 "$HERE/main.cpp" "$HERE/out/core.o" "$HERE/out/tinygps.o" -o "$2"
