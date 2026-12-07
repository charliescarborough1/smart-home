# smart-home

ESP32 / Arduino sketches for a DIY home-automation setup.

> This is a generic copy. All credentials, addresses and device identifiers have been replaced
> with `YOUR_*` placeholders. Fill them in before use, and keep real values out of version control.

## Contents

| Path | What it is |
|---|---|
| `rf_hub/` | ESP32 + CC1101 RF remote hub. Learns, saves and replays 433 MHz remote codes through a phone-friendly web page, with a simple JSON API. Buttons are stored on the ESP32 in LittleFS. The page can optionally show smart plugs through a small companion server (not included). |
| `wifi_sniffer.ino` | Passive Wi-Fi activity logger for an ESP32. Counts frames and bytes per device from 802.11 headers (payloads are encrypted and never read) and sends batched UDP summaries to a logging host. 2.4 GHz only. |
| `receiver/` | Python UDP receiver for the Wi-Fi sniffer. Run `python3 receiver/receiver.py` on the logging host. Writes a CSV per run to `./logs/` (gitignored), prints a live per-device table, and looks up vendor names from Wireshark's `manuf` file if present. Options: `--port`, `--logdir`, `--table-every`. |
| `nec_sweep/` | ESP32 IR sketch that sweeps NEC commands to discover which ones a device responds to. |
| `tinytura/` | Example TinyTuya config (`tinytuya.example.json`) and device list (`devices.example.json`) with placeholder values. |
| `libraries.zip` | The Arduino libraries used: rc-switch, SmartRC-CC1101-Driver-Lib and IRremoteESP8266. Unzip into your Arduino `libraries` folder. |

## Placeholders to replace
| Placeholder | Where | Meaning |
|---|---|---|
| `YOUR_WIFI_SSID` | `wifi_sniffer.ino`, `rf_hub/rf_hub.ino` | Your 2.4 GHz Wi-Fi network name |
| `YOUR_WIFI_PASSWORD` | same | Its password |
| `YOUR_LOG_HOST_IP` | `wifi_sniffer.ino` | IP of the machine receiving UDP logs |
| `YOUR_SERVER_IP` | `rf_hub/page.cpp` | IP of the companion server for the plugs panel |
| `YOUR_TUYA_*` | `tinytura/*.example.json` | Tuya cloud API credentials and device keys |

Tip: move these into a `secrets.h` (or untracked config file) and add it to `.gitignore`.

## Setup
1. In the Arduino IDE, install the `esp32` board package (Espressif) and pick "ESP32 Dev Module".
2. Unzip `libraries.zip` into your Arduino `libraries` folder.
3. Fill in the placeholders, open a sketch and upload.
4. CC1101 wiring is described in the header comment of `rf_hub/rf_hub.ino`. The CC1101 is 3.3 V only.

## Legal and safety
Use the Wi-Fi sniffer only on networks you own or have permission to monitor. Only transmit RF
or IR codes on devices you own, within the rules for your region.
