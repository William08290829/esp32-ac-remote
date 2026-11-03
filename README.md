# ESP32 IR Air-Conditioner Remote

Control two home air conditioners from a phone with one ESP32 and an infrared LED.
Before leaving home, place the board in the room you want to control, pick the AC model in the app,
then turn it on/off, set the temperature and fan speed, and read back the room temperature and humidity.

| AC | Remote | Protocol | How it was obtained |
|---|---|---|---|
| HERAN split unit | RG10T(F)/BGEF | COOLIX 24-bit | Field layout reverse-engineered from captures (see [docs/protocol-notes.md](docs/protocol-notes.md)) |
| Panasonic window unit | — | PANASONIC_AC, 27 bytes, model DKE | Captured remote state used as a template |

## Architecture

```
Blynk app ─────────TLS──> blynk.cloud ───TLS───┐
                                               ├──> ESP32 ──IR──> air conditioner
Adafruit Dashboard ──> Adafruit IO ──TLS───────┘        └── DHT11 room temp / humidity
```

The ESP32 is the single source of truth: a command from either interface updates its state,
which is then pushed back to both, so the two interfaces always agree.

## Features

- Power, temperature (17–30 °C) and four fan speeds; settings are staged and only transmitted when you press **Send**
- Switch between HERAN and Panasonic from the app; the choice is stored in the ESP32's NVS and survives power cycles
- Room temperature and humidity uploaded every 5 minutes
- Boot-time self-test: encoder output must match the captured remote signals bit for bit
- Serial commands to exercise every feature without a network connection

## Hardware

| Part | Purpose |
|---|---|
| NodeMCU-32S (ESP32-D0WD, dual core) | Controller |
| 940 nm 5 mm IR LED | Transmitter |
| PN2222 NPN transistor | LED driver |
| 22–47 Ω resistor | LED current limit |
| 1 kΩ resistor | Transistor base |
| DHT11 module | Temperature / humidity |

![Wiring diagram](docs/images/wiring.svg)

Details (resistor choice, adding a second LED, DHT11 notes) are in [docs/wiring.md](docs/wiring.md).

## Development environment

**Arduino IDE 2.x** with the ESP32 board package (Boards Manager URL:
`https://espressif.github.io/arduino-esp32/package_esp32_index.json`). Select the `NodeMCU-32S` board.

Install from the Library Manager:

| Library | Author | Notes |
|---|---|---|
| Blynk | Blynk | choose INSTALL ALL for dependencies |
| PubSubClient | Nick O'Leary | |
| IRremoteESP8266 | David Conran | not "IRremote" |
| DHT sensor library | Adafruit | choose INSTALL ALL for dependencies |

Tested with: ESP32 core 3.3.12, Blynk 1.3.5, DHT sensor library 1.4.7.
<!-- TODO: add the actual IRremoteESP8266 and PubSubClient versions (shown in the Library Manager) -->

## First-time setup

1. **Copy** `firmware/ac_controller/secrets.example.h` to `secrets.h` in the same folder
2. Fill in your WiFi, Adafruit IO and Blynk credentials in `secrets.h`
3. Open `firmware/ac_controller/ac_controller.ino` in the Arduino IDE and upload

`secrets.h` is listed in `.gitignore` and will never be committed.

### Blynk datastreams

| Pin | Name | Type | Range | Suggested widget |
|---|---|---|---|---|
| V0 | Power | Integer | 0–1 | Switch |
| V1 | Temperature | Integer | 17–30 | Step H |
| V2 | Fan | Integer | 0–3 | Segmented Switch (Min / Med / Max / Auto — order matters) |
| V3 | Send | Integer | 0–1 | Button (Push) |
| V4 | Status | String | — | Labeled Value |
| V5 | AC model | Integer | 0–1 | Menu (HERAN / Panasonic — order matters) |
| V6 | Room temp | Double | 0–50 | Gauge |
| V7 | Humidity | Double | 0–100 | Gauge |

### Adafruit IO feeds

`ac-cmd` (commands), `ac-state` (status), `ac-temp`, `ac-hum`.

Use **Momentary Button** blocks only, and **leave the Release Value empty** — otherwise releasing a button
publishes `0`, which the firmware treats as "power off".

## Serial commands (115200 baud)

| Key | Action |
|---|---|
| `1` / `0` | Stage power on / off (not transmitted yet) |
| `+` / `-` | Temperature ±1 |
| `f` | Cycle fan speed |
| `m` | Switch between HERAN and Panasonic |
| `g` | Transmit the current settings |
| `h` | Read and upload temperature / humidity now |
| `r` | Diagnostic: transmit the captured Panasonic 27-byte state untouched |
| `s` / `t` / `?` | Status / self-test / help |

## Tools

- `tools/decode_ir_raw.py` — decodes the `rawIRTimings` array printed by IRremote `ReceiveDump` into bytes (MSB/LSB selectable, optional Panasonic checksum check)
- `tools/gen_wiring.py` — regenerates `docs/images/wiring.svg`

## Known issues

- Panasonic "Min" fan maps to `kPanasonicAcFanMin`, a value never seen in the captured remote signals and possibly
  rejected by the window unit. If it doesn't respond, change `PANA_FAN[0]` to `kPanasonicAcFanLow`.
- The Panasonic window unit is sensitive to the IR angle. Use a 22 Ω LED resistor, or add a second LED in parallel aimed at the ceiling.
- The Adafruit IO connection uses `setInsecure()`: traffic is encrypted but the server certificate is not verified. The Blynk connection does verify it.

## Credits

Protocol definitions and the IR transmit implementation come from [IRremoteESP8266](https://github.com/crankyoldgit/IRremoteESP8266).
