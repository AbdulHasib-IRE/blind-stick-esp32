#!/bin/sh
# Builds the firmware of ../Blind_Stick and the eight source variants of ../ablations for the host (32-bit).
# Needs g++ with 32-bit support (g++-multilib) and, in ./ext, ArduinoJson 7.4.2 and TinyGPSPlus 1.1.0 (see README).
set -e
cd "$(dirname "$0")"
./build.sh ../Blind_Stick/Blind_Stick.ino out/design
for a in abl_D1 abl_D2 abl_D3 abl_D5 abl_D6 abl_deb abl_fifo abl_sf; do ./build.sh ../ablations/$a/Blind_Stick.ino out/$a; done
ls -l out
