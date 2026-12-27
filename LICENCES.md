# Licences

## This project

Copyright (C) 2026 weirders

The code, drawings and guides of this project are free software under the GNU General Public License, version 3 only (`GPL-3.0-only`). The full text is in [`LICENSE`](LICENSE).
You may use, change and share them. If you share a changed version, or firmware built from it, you have to give its source under the same licence. There is no warranty.

## Parts made by others

These keep their own licences. The texts are in [`tools/licences`](tools/licences). None of the code of the libraries is in this repository: `fetch_components.sh` downloads it. A built firmware does contain it.

| Part | Used for | Licence |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) | the base of the firmware | Apache-2.0, with parts under their own licences, see its documentation |
| [M5GFX](https://github.com/m5stack/M5GFX), [M5Unified](https://github.com/m5stack/M5Unified) | screen, touch, sound | MIT |
| [MicroLink](https://github.com/CamM2325/microlink) | Tailscale | MIT, its WireGuard code BSD-3-Clause |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson), [cJSON](https://github.com/DaveGamble/cJSON) | JSON | MIT |
| [TinyUSB](https://github.com/hathach/tinyusb) | the USB drive | MIT |
| [Inter](https://github.com/rsms/inter) | letters, as pictures in `core/fonts_data.h` | SIL Open Font License 1.1 |
| [Material Design Icons](https://github.com/Templarian/MaterialDesign) | icons, as pictures in `core/fonts_data.h` | Apache-2.0 |
| [sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx) | speech recognition on the PC, downloaded by `bridge.py setup` | Apache-2.0 |
| Parakeet TDT 0.6B v3 by NVIDIA | the speech model, downloaded by `bridge.py setup` | CC BY 4.0 |

The lists in `core/ids_data.h`, made by `tools/make_ids.py`:

| List | From | Licence |
|---|---|---|
| Makers by address | IEEE, by way of [oui-data](https://github.com/silverwind/oui-data) | BSD-2-Clause |
| Bluetooth companies and services | [bluetooth-numbers-database](https://github.com/NordicSemiconductor/bluetooth-numbers-database), Copyright (c) 2019 - 2020 Nordic Semiconductor ASA, and the Bluetooth SIG | BSD-style |
| Smart home devices | [Home Assistant](https://github.com/home-assistant/core), [xiaomi-ble](https://github.com/Bluetooth-Devices/xiaomi-ble) | Apache-2.0 |
| SwitchBot models | [pySwitchbot](https://github.com/sblibs/pySwitchbot) | MIT |
| BTHome values | [bthome-ble](https://github.com/Bluetooth-Devices/bthome-ble) | MIT |

The maps on the watch come from PDOK (© Kadaster, CC BY 4.0) and OpenStreetMap (© OpenStreetMap contributors), and are fetched when you look at them.

The idea of the Nearby page comes from [Dragon Detector](https://github.com/valleytechsolutions/Dragon-Detector) (MIT). How trackers announce themselves was checked against the source of
AirGuard, and the drone messages follow Open Drone ID. Neither is copied.
