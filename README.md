# Xiaomi Light Bar over BLE for ESPHome

Control the Xiaomi Mi Computer Monitor Light Bar (MJGJD01YL) from Home Assistant with one ESP32-S3. No extra radio module, no soldering, and **the board stays online**: no Wi-Fi drop and no reboot after a command.

[![CI](https://github.com/mb26-dev/esphome-xiaomi-lightbar-ble/actions/workflows/ci.yml/badge.svg)](https://github.com/mb26-dev/esphome-xiaomi-lightbar-ble/actions/workflows/ci.yml)
[![License](https://img.shields.io/badge/license-GPL--3.0-blue)](LICENSE)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-ff5e5b?logo=kofi&logoColor=white)](https://ko-fi.com/mb26dev)

The original dial keeps working.

<img src="images/sticks3-and-dial.jpg" width="420" alt="M5Stack StickS3 showing brightness, color and scene of the light bar, next to the original dial">

## Why another one

[cepheiden/esphome-xiaomi-lightbar](https://github.com/cepheiden/esphome-xiaomi-lightbar) showed that an ESP32-S3 can talk to this lamp with its own radio. It takes the radio away from Wi-Fi for that and restarts the chip after each batch of commands, so the board is offline for about 3 to 4 seconds.

This component goes another way. It hides the lamp command inside a normal Bluetooth 5 advertising packet. Wi-Fi and Bluetooth share the radio as usual, and the connection to Home Assistant stays up.

| | This component | Register method |
|---|---|---|
| Offline after a command | no | about 3 to 4 s |
| Lamp frequencies used | 2 of 4 | 4 of 4 |
| ESP-IDF | ESPHome default | pinned to 5.5.5 |

## What you need

- Light bar **MJGJD01YL** with its round dial. The newer 1S (MJGJD02YL) has its own Wi-Fi and is not supported here.
- An **ESP32-S3** with at least 4 MB flash. Other chips are blocked in the config because nobody has tested them yet.
- The six-digit ID of your dial, see below.

Tested with one lamp and an M5Stack StickS3 on ESPHome 2026.12.3. In 673 pings at 0.2 s intervals while the lamp was being controlled, one got lost.

## Find your dial ID

The lamp only listens to its own dial, so the component needs the dial's ID. You read it once, with the same ESP32-S3:

1. Follow the receiver steps in the [guide of cepheiden's project](https://github.com/cepheiden/esphome-xiaomi-lightbar/blob/main/AGENTS.md). They put a temporary receiver on the board and **replace its firmware**, so back it up first if you need it.
2. Run `python -m tools.learn --port PORT` from that repository and turn the dial next to the board.
3. Note the six digits.

With an nRF24L01 module at hand, the scanner in [lamperez/xiaomi-lightbar-nrf24](https://github.com/lamperez/xiaomi-lightbar-nrf24) works too.

## Install

Copy [examples/minimal.yaml](examples/minimal.yaml) into your ESPHome Device Builder and add the values from [secrets.example.yaml](examples/secrets.example.yaml) to your secrets. The first installation goes over USB, later ones over the air.

The parts that matter:

```yaml
external_components:
  - source: github://mb26-dev/esphome-xiaomi-lightbar-ble@main
    components: [xiaomi_lightbar_ble]

wifi:
  power_save_mode: light   # required, Wi-Fi and Bluetooth share one radio

xiaomi_lightbar_ble:
  remote_id: "ABCDEF"      # your dial ID
  send_time: 240ms         # how long each frame is repeated

light:
  - platform: xiaomi_lightbar_ble
    id: bar
    output_id: bar_out
    name: None
    gamma_correct: 1.0
    restore_mode: RESTORE_DEFAULT_ON
```

### M5Stack StickS3

[examples/m5stack-sticks3.yaml](examples/m5stack-sticks3.yaml) turns the stick into a small remote with a display: bars for brightness and color, four scenes, and a screen that goes dark after 15 seconds.

| Button | Short press | Hold |
|---|---|---|
| A (front) | on / off | dim the selected bar |
| B (side) | select brightness or color | next scene |

## Good to know

- **The state is an estimate.** The lamp sends nothing back. If you use the dial, Home Assistant does not notice.
- **Power is a toggle.** If Home Assistant shows the wrong state, call `id(bar_out).sync_power()`. It corrects the display and sends nothing. The examples have a button for it.
- **16 steps** each for brightness and color temperature (about 2700 to 6500 K).
- A change takes roughly half a second: two frames of 240 ms plus a short wait that merges slider movements. A shorter `send_time` is faster, but how low you can go is not measured yet.
- The component owns the Bluetooth controller. It cannot run together with `esp32_ble`, `bluetooth_proxy` or a BLE tracker.

## How it works

The dial sends 2 Mbit/s GFSK with about 500 kHz deviation. That is very close to the LE 2M mode of Bluetooth 5, and two of the four dial frequencies are Bluetooth channels: 2406 MHz is data channel 1 and 2468 MHz is data channel 31.

1. The lamp frame is built as usual, with dial ID, counter and checksum.
2. Bluetooth scrambles every packet with a known sequence (whitening). The component applies the same sequence first, so both cancel out and the plain lamp frame goes on air.
3. A channel map keeps the packets with the payload on channels 1 and 31. The short announcement before them uses the normal advertising channels.
4. The lamp finds its sync word in the middle of the packet and ignores the rest.

Only the controller is used, through standard HCI commands. There are no undocumented registers.

## Development

`python3 -m unittest discover -s tests -v` checks the frame format and the whitening without a radio. CI also builds both examples.

Reports about other ESP32 chips, distance and shorter send times are welcome in the [issues](https://github.com/mb26-dev/esphome-xiaomi-lightbar-ble/issues).

## Credits

- [lamperez/xiaomi-lightbar-nrf24](https://github.com/lamperez/xiaomi-lightbar-nrf24) for the protocol documentation
- [cepheiden/esphome-xiaomi-lightbar](https://github.com/cepheiden/esphome-xiaomi-lightbar) for the ESP32-S3 project that started this, the dial reader and the measured deviation
- The WazaBee research for the idea of hiding other protocols in Bluetooth packets

Independent project, not affiliated with Xiaomi. GPL-3.0-or-later, see [LICENSE](LICENSE).
