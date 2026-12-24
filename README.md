# Blind Stick: firmware, server, host test bench and results

ESP32 cane for blind users with its own server and family dashboard, together with the host test bench that runs the unmodified firmware and the result files of all runs.

Everything here was run on a host computer. No file in this repository is a measurement on the hardware.

| Folder / file | Contents |
|---|---|
| `Blind_Stick/` | Firmware (Arduino sketch, `config.h`, decision logic in `logic.h`, `secrets.h` with placeholders) |
| `web_dashboard/` | Server and dashboard (PHP with SQLite, no other service needed); `config.php` holds placeholders |
| `simulator.py` | Sends demonstration data to the server in the format of the stick |
| `ablations/` | Eight variants of the firmware source, each with one mechanism removed |
| `bench/` | Host test bench: replacement layer for the Arduino core and the devices, models of scene, link and server, experiments |
| `server_tests/` | Scripted checks and timing of the real server, end-to-end session with the bench firmware |
| `results/` | Result files of all runs (`e1` to `e9`), `summary.json`, `derived.json` |
| `analysis/` | `an.py` (statistics, writes `results/summary.json`), `derived.py` (cost, geometry and power budgets from the bill of materials and datasheet values) |

## Before use: what you must set

- `Blind_Stick/secrets.h`: `SERVER_URL`, `DEVICE_KEY`, `WIFI_NETWORKS`.
- `web_dashboard/config.php`: `DASH_PASSWORD`, `DEVICE_KEY` (same as in the firmware), optionally the Telegram token and chat ids.

The values in this repository are placeholders. Do not commit real credentials.

## Hardware and pin map

ESP32 development board (38 pins); HC-SR04 (trigger 5, echo 18 through a 1 k / 2 k divider); VL53L0X and DS3231 on I2C (data 21, clock 22); flame module on 34; moisture sensor board with probe on 35; NEO-6M on serial 2 (16, 17); DFPlayer Mini on serial 1 (13, 14 through 1 k); active buzzer on 23; coin vibration motor on 19 through 1 k, 2N2222 and 1N4007; SOS button on 25 and time button on 4 (internal pull-ups); two 18650 cells with an LM2596 converter set to 5 V.

Arduino libraries: ArduinoJson 7, TinyGPSPlus, Adafruit_VL53L0X, RTClib, DFRobotDFPlayerMini; Arduino core for the ESP32.

## Building the bench

Requirements: Linux, `g++` with 32-bit support (`g++-multilib`), PHP 8 with SQLite for the server tests, Python 3 with numpy, pandas, scipy and openpyxl.

```
mkdir -p bench/ext
git clone --depth 1 --branch v7.4.2 https://github.com/bblanchon/ArduinoJson bench/ext/ArduinoJson
git clone --depth 1 --branch v1.1.0 https://github.com/mikalhart/TinyGPSPlus bench/ext/TinyGPSPlus
bench/build_all.sh          # out/design and the eight variants
bench/run_e1.sh bench/out/design --queue      # the 38 scripted checks, about a minute
bench/run_all.sh            # every experiment; several hours
```

The build is 32-bit on purpose: `long`, pointers and the millisecond counter then have the widths of the controller.

Builds and the result labels they produce:

| Binary | Mechanism removed | Label in the result files |
|---|---|---|
| `design` | none | `design` |
| `design --single` | separate execution contexts (scheduler mode) | `single` |
| `abl_deb` | debounce | `no_debounce` |
| `abl_D1` | hazard-first window | `no_hazard_first`, `e1_abl_D1` |
| `abl_sf` | store-and-forward | `no_store` |
| `abl_fifo` | protection of SOS entries in the buffer | `plain_fifo` |
| `design --nodedupe` | identifiers on the server (server model option) | `no_dedupe_loss` |
| `abl_D6` | SOS in flash | `e1_abl_D6` |
| `abl_D2` | clock seeding | `e1_abl_D2` |
| `abl_D3` | dry reference in flash | `e1_abl_D3` |
| `design` without `--queue` | command queue (server model option) | `e1_abl_D4` |
| `abl_D5` | echo liveness | `e1_abl_D5` |

`results/e7_server_single_slot.csv` holds the 13 server checks for a server build with one command slot instead of the queue; that server variant is not part of this repository.

## Server tests

```
server_tests/make_test_server.sh 8131 &        # copy of web_dashboard with test credentials on 127.0.0.1
python3 server_tests/server_tests.py 8131 /tmp/stick_test_server_8131 design
python3 server_tests/server_timing.py 8131 /tmp/stick_test_server_8131      # fills the database to 90 days; slow
python3 server_tests/e2e.py 8131 /tmp/stick_test_server_8131               # bench firmware against the real server
```

All tests talk to a server on the local machine only.

## Analysis

```
python3 analysis/derived.py     # results/derived.json
python3 analysis/an.py          # results/summary.json
```

Seeds are fixed; a build and the design receive the same seed and therefore the same inputs. Timing results of `server_timing.py` depend on the machine; the bench results do not.

## Licence

See `LICENSE`.
