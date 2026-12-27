# Changing and building it

## What is where

The folder `core` holds everything that does not know the hardware, so it also runs on a PC. `main` is the part for the watch, `sim` the part for the PC.
`patches` has a change to MicroLink that `fetch_components.sh` applies.

| What | Where |
|---|---|
| Colours | `core/theme.h` |
| What Wick does and when | `core/ui_wick.cpp` |
| Wick's animations | `tools/wick-anim`, see the README there. How smooth: `core/avatar.h` |
| Screens and gestures | `core/ui.cpp` |
| Reading the glass and the buttons | `main/input.cpp`, `core/touch_filter.h` |
| Home Assistant | `core/ha_client.cpp` |
| Hermes | `core/hermes_client.cpp` |
| Claude, on the watch and on the PC | `core/bridge_client.cpp`, `bridge/bridge.py` |
| Choosing chats and dictating | `core/agents.cpp` |
| Wick's character and needs, and his own screen | `core/pet.cpp`, `core/pet_room.h` |
| Reading the calendar | `HaClient::fetchCalendar` in `core/ha_client.cpp`, `core/appointments.cpp` |
| Signal safari: which device is which monster, the collection, its page, the pictures | `core/safari.cpp`, `core/ui_safari.cpp`, `core/monsters.h`, `core/wick_anim.cpp` |
| The devices on the network, their web pages and ports | `core/net_scan.cpp`, `core/ui_network.cpp`, `main/net_world.cpp` |
| What is nearby: recognising it, the log, the page, the radio, the USB drive | `core/spotter.cpp`, `core/identify.cpp`, `core/ids_data.h` (made by `tools/make_ids.py`), `core/spot_log.cpp`, `core/ui_nearby.cpp`, `main/scanner.cpp`, `main/usb_drive.cpp` |
| Choosing a Wi-Fi network, its page and keyboard | `core/wifi_joiner.cpp`, `core/ui_wifi.cpp` |
| The timers, their page, recording and playing | `core/timers.cpp`, `core/ui_timers.cpp`, `main/speaker.cpp` |
| The alarm clock and its page | `core/alarms.cpp`, `core/ui_alarm.cpp` |
| The message before an appointment | `core/reminder.cpp` |
| The menu, the order of the pages | `core/ui_menu.cpp`, `core/page_row.cpp` |
| The page *Web app*, what it tells the browser and what the browser may do | `core/ui_app.cpp` |
| Pairing, encryption and the pictures for the web app | `core/app_link.cpp`, `core/app_link.h` |
| The web app itself | `docs/index.html`, `docs/sw.js` |
| Rain in the coming hours | `core/weather.cpp`, `HaClient::fetchWeather` in `core/ha_client.cpp` |
| When someone sets off, the stopwatch | `core/movement.cpp`, `core/stopwatch.h` |
| The keyboard for the PC, and its keys | `main/keyboard.cpp`, `core/pc_link.h` |
| The angle of the knife | `core/knife.cpp` |
| The spirit level, the vibration meter and their page | `core/level.cpp`, `core/shake.cpp`, `core/ui_measure.cpp`, reading the sensor in `main/input.cpp` |
| When the screen dims, goes dark and sleeps | `core/screen_power.h` |
| What the buttons do, Tailscale | `main/main.cpp` |
| New firmware over Wi-Fi | `core/updater.cpp`, `core/ui_update.cpp`, `main/updates.cpp`, and `update` in `setup.py` |
| The screen after a crash | `main/report.cpp` |

## Building the firmware

With ESP-IDF 6.1.1:


```
./fetch_components.sh
```

```
idf.py build flash
```

`setup.py` takes its files from the folder `firmware`. Copy these there after your own build:

| From `build/` | To `firmware/` |
|---|---|
| `stopwatch-remote.bin` | `stopwatch-remote.bin` |
| `bootloader/bootloader.bin` | `bootloader.bin` |
| `partition_table/partition-table.bin` | `partition-table.bin` |
| `ota_data_initial.bin` | `ota_data_initial.bin` |

## The simulator

It runs the screens on a PC (Linux, needs `libsdl2-dev`, `libcurl4-openssl-dev`, `libssl-dev` and `zlib1g-dev`):

```
./fetch_components.sh
```

```
cmake -S sim -B build-sim && cmake --build build-sim
```

Config.json: the settings as JSON:

```
echo "shot home" | build-sim/sim config.json output-folder
```

`config.json` has the same names as `settings.toml`. Only `wifi_ssid` is required, and `"tailscale": false` leaves out Tailscale. With `SIM_APP_PORT` set to a port number,
a TCP connection to that port takes the place of the Bluetooth radio for the web app, with two bytes for the length (highest first) before every packet.

## The web app and the watch

One Bluetooth service, `7769636b-0000-4f1a-9a51-6d3573746f70`. The browser writes to the characteristic with `-0001-` in that place and listens to the one with `-0002-`.
Every message is cut into packets. The first byte of a packet has bit 0 for the first and bit 1 for the last one.

| Message | From | What it holds |
|---|---|---|
| `H` | app | its id (8 bytes) and a random number A (16) |
| `K` | watch | I know you, and a random number W (16). From here on everything is sealed |
| `U` | watch | I do not know you |
| `P` | app | SHA-256 of what `R` will hold |
| `Q` | watch | its P-256 public key (65) and W (16) |
| `R` | app | its public key (65), A (16), id (8) and name |
| `Y`, `N` | watch | the owner tapped Yes, or No |
| `E` | both | sealed with AES-256-GCM. Inside: `J` and JSON, or `P` and a picture |

- Both sides show SHA-256(`wick code`, the hash from `P`, the key and W from `Q`), first four bytes, modulo a million. Somebody in between cannot make both
  numbers equal, because the app is bound to its key by `P` before the watch shows its own.
- The key they keep is HMAC(the shared secret, `wick long`, both public keys). Each connection has its own two keys, made from that one with A and W.
- The nonce is a counter for each direction, so a message cannot be repeated or left out.
- A picture is 233 by 233 dots of RGB565, XOR with the one before, made smaller with zlib.

The JSON messages are listed at the top of `core/ui_app.cpp` and in `docs/index.html`.
