<div align="center">

# BFU-KB56

**A compact 56-key Ukrainian / English keyboard module for microcontrollers, over I2C.**

Plug it into an ESP32, Raspberry Pi or any I2C host and read ready-to-use UTF-8 characters — `й`, `ї`, `ґ`, `₴`
and `ʼ` included. No scan codes, no layout tables on the host.

[![License: Apache-2.0](https://img.shields.io/badge/firmware-Apache--2.0-blue.svg)](LICENSE)
[![Protocol: CC BY 4.0](https://img.shields.io/badge/protocol-CC%20BY%204.0-lightgrey.svg)](LICENSES/CC-BY-4.0.txt)
![MCU: STM32G030](https://img.shields.io/badge/MCU-STM32G030-03234B.svg)
![Bus: I2C](https://img.shields.io/badge/bus-I2C%20100%2F400%20kHz-2ea44f.svg)
[![YouTube: Brain From Ukraine](https://img.shields.io/badge/YouTube-Brain%20From%20Ukraine-FF0000?logo=youtube&logoColor=white)](https://www.youtube.com/@brainfromukraine)
[![Discord](https://img.shields.io/badge/Discord-join-5865F2?logo=discord&logoColor=white)](https://discord.gg/zpVgjRxdQJ)

<img src="docs/img/bfu-kb56-esp32.jpg" alt="BFU-KB56 in a 3D-printed case with the backlight on, connected to an ESP32-S3, next to a bare board" width="760" />

</div>

## Features

- **56 keys**, 5 × 12 matrix with a diode per key: no ghosting, any combination of held keys is detected.
- **Two layouts out of the box:** Ukrainian ЙЦУКЕН (with ґ, є, і, ї, ʼ, ₴) and English QWERTY, plus an Fn layer
  with F1–F12, Esc, Del, Tab, navigation keys and symbols.
- **Your own layout, from a phone:** the [ESP32-S3 flasher](tools/esp32-flasher) serves a web page where you click
  a key and type what it should send, with and without Shift, then save it to the keyboard. Any Unicode character
  works, so the same board serves other alphabets too (Polish, German, Georgian and so on); Ukrainian and English
  are one example. Layouts can be shared as files and stay in the keyboard through firmware updates.
- **Host-friendly I2C protocol:** a 16-event FIFO, 8 bytes per event with final UTF-8 text and modifier state,
  an active-low INT line; an event leaves the queue only after all 8 of its bytes were sent, and a full queue is
  flagged in `STATUS`.
- **Typing comfort:** 5 ms debounce (Space release 30 ms, against the long cap rocking), configurable auto-repeat,
  Caps Lock, UA layout LED.
- **Per-key backlight:** 57 white LEDs, one under every key. Fn + the language key (🌐, marked with a
  sun): tap to switch on or off, hold to dim or brighten.
- **Low power:** Stop mode when idle (≈ 12 µA, design estimate), wake-up on any key or on the host addressing the
  keyboard.
- **Ready to use:** every keyboard ships with the firmware installed, both layouts included. No flashing needed.
- **Field-updatable:** if a newer firmware comes out, one I2C command switches to the STM32 ROM bootloader, so it
  can be installed through J1 with any ESP32-S3 board and the included [flasher sketch](tools/esp32-flasher).
  The bootloader lives in ROM, and SWD always remains as a fallback.
- **Bare-metal firmware:** plain C11 on CMSIS, no HAL, ≈ 9 KB of flash.

## The board

<table>
  <tr>
    <td width="33%"><img src="docs/img/bfu-kb56-top.jpg" alt="Top of the board: 57 switches with a white LED under each" /></td>
    <td width="33%"><img src="docs/img/bfu-kb56-bottom.jpg" alt="Back of the board: STM32G030, J1 connector, SWD pads J2 and jumpers" /></td>
    <td width="33%"><img src="docs/img/bfu-kb56-backlight.jpg" alt="BFU-KB56 in the dark with the backlight on" /></td>
  </tr>
  <tr>
    <td align="center">Top: 56 keys (Space has two switches), a white LED under each</td>
    <td align="center">Back: STM32G030, J1, SWD pads and jumpers, with the pinout printed</td>
    <td align="center">Backlight on, with 3D-printed keycaps and case</td>
  </tr>
</table>

Board size 100 × 50 mm, four M2 holes. Connector, jumpers and power figures: [docs/HARDWARE.md](docs/HARDWARE.md).

## Quick start

The keyboard comes with the firmware already installed: wire it up and read the keys.

Wire the keyboard to an ESP32 (see [docs/HARDWARE.md](docs/HARDWARE.md) for other hosts; on an ESP32-S3, which has
no GPIO 22, use for example GPIO 8, 9 and 7 and change the pins in the code):

| Keyboard J1 | ESP32 |
|---|---|
| 1 GND | GND |
| 2 VCC | 3V3 |
| 3 SDA | GPIO 21 |
| 4 SCL | GPIO 22 |
| 5 INT | GPIO 4 |

Then read events with the standard Arduino `Wire` library:

```cpp
#include <Wire.h>

constexpr uint8_t KB_ADDR = 0x5E;
constexpr int KB_INT = 4;

bool readReg(uint8_t reg, uint8_t &value) {
  Wire.beginTransmission(KB_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(KB_ADDR, (uint8_t)1) != 1) return false;
  value = Wire.read();
  return true;
}

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22, 400000);
  pinMode(KB_INT, INPUT_PULLUP);
  uint8_t id = 0;
  if (readReg(0x00, id) && id == 0x4B) Serial.println("BFU-KB56 found");
  else                                 Serial.println("BFU-KB56 not found: check the wiring");
}

void loop() {
  if (digitalRead(KB_INT) == HIGH) return;       // INT is low while events are waiting
  uint8_t n = 0;
  if (!readReg(0x04, n) || n == 0) return;       // COUNT
  if (n > 16) n = 16;                            // the queue holds at most 16 events
                                                 // (bit 7 of STATUS, 0x03, is set if a full queue dropped events)

  for (uint8_t i = 0; i < n; i++) {              // one event (8 bytes) per read
    Wire.beginTransmission(KB_ADDR);
    Wire.write(0x10);                            // FIFO
    if (Wire.endTransmission(false) != 0) return;
    if (Wire.requestFrom(KB_ADDR, (uint8_t)8) != 8) return;   // an event not fully sent stays queued: try again later
    uint8_t ev[8];
    for (uint8_t &b : ev) b = Wire.read();
    if (ev[0] != 1 && ev[0] != 3) continue;      // press or auto-repeat
    if (ev[4]) Serial.write(ev + 4, strnlen((const char *)ev + 4, 4));   // UTF-8 text
    else       Serial.printf("[special 0x%02X]", ev[5]);                 // arrows, F-keys, ...
  }
}
```

The full register map, event format and command set are in [docs/PROTOCOL.md](docs/PROTOCOL.md).
Reading one event per transaction also fits the 32-byte `Wire` buffer of AVR boards. Burst reads of up to 16
events are possible too, see the FIFO rules in [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Changing the layout

Connect the keyboard to an ESP32-S3 board running the [flasher sketch](tools/esp32-flasher) (the same wiring as
for updates). The board starts its own Wi-Fi network: connect a phone or computer to it and open
`http://192.168.4.1`.

1. Pick the layer (UA, EN or Fn) and click a key.
2. Enter what it should type without and with Shift: any character, an arrow, Home/End, Page Up/Down or F1–F12.
3. Press **Save to keyboard**. The keyboard types with the new layout at once and keeps it after power-off.

**Export file** and **Import file** save and load a whole layout, **Factory layout** brings back the original
one. Shift, Fn, Ctrl, Alt and the language key cannot be changed, so the keyboard always stays usable.
The layout editor needs keyboard firmware 1.2.0 or later; the same page installs it. To change the layout from your
own host, see [User key map](docs/PROTOCOL.md#9-user-key-map).

## Documentation

| Document | Contents |
|---|---|
| [docs/PROTOCOL.md](docs/PROTOCOL.md) | I2C protocol v1.2: transactions, registers, event format, FIFO, commands, key map |
| [docs/HARDWARE.md](docs/HARDWARE.md) | Connector pinout, solder jumpers, wiring, SWD programming, power figures |
| [CHANGELOG.md](CHANGELOG.md) | Release history |

## Building

Requirements: `arm-none-eabi-gcc` (Arm GNU Toolchain 10 or newer), CMake ≥ 3.21 and Make.

```sh
# Ubuntu / Debian
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi cmake make openocd
```

On Windows and macOS, install the [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads),
CMake, [Ninja](https://ninja-build.org/) and (for flashing)
[STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html), add them to `PATH`, and configure
with `cmake --preset keyboard -G Ninja`.

```sh
cmake --preset keyboard && cmake --build --preset keyboard
```

The firmware is written to `build/keyboard/bfu-kb56.{elf,hex,bin}`. The build also writes
`tools/esp32-flasher/firmware.h`, the same image for the ESP32-S3 flasher.

The CMake option `-DDEBUG_KEEP_SWD_IN_STOP=ON` keeps the debug port alive in Stop mode (handy for debugging, at
the cost of a higher sleep current).

## Updating the firmware

You do not need to flash the keyboard: it ships with the firmware installed. Update it only to install a newer
firmware version.

### With an ESP32-S3

[`tools/esp32-flasher`](tools/esp32-flasher) is an Arduino sketch for any ESP32-S3 board. It updates the keyboard
through the J1 connector alone, over I2C, in about 3 seconds: connect J1 to GPIO 8, 9 and 7 as shown in its README,
upload the sketch and send `u` in the Serial Monitor, or use **Firmware update** on its web page. Your saved layout
stays. It can also program a blank chip over the SWD pads and check every key.
See [its README](tools/esp32-flasher/README.md) for the wiring and commands.

Each [release](https://github.com/BrainFromUkraine/bfu-kb56/releases/latest) includes the sketch with that
firmware already inside (`bfu-kb56-esp32-flasher-<version>.zip`), so you only need the Arduino IDE.

### With an ST-LINK (SWD)

Connect an ST-LINK to the SWD pads on the back of the board (pinout in
[docs/HARDWARE.md](docs/HARDWARE.md#swd-pads-j2--programming)), then either:

```sh
cmake --build --preset keyboard --target flash        # OpenOCD
```

or

```sh
STM32_Programmer_CLI -c port=SWD mode=UR -w build/keyboard/bfu-kb56.hex -v -rst
```

Both connect under reset, so the firmware's sleep mode does not interfere.

## Contributing

Bug reports, protocol questions and pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md)
first.

## License

| Part | License |
|---|---|
| Firmware, tests and the ESP32-S3 flasher | [Apache License 2.0](LICENSE) |
| Documentation in `docs/`, including the protocol specification | [CC BY 4.0](LICENSES/CC-BY-4.0.txt) |
| `third_party/` (Arm CMSIS, ST CMSIS Device G0) | Apache License 2.0, see the license files in each directory |

Copyright © 2026 BFU Electronics LTD. See [NOTICE](NOTICE).

The BFU-KB56 hardware design (schematic, PCB layout and bill of materials) is proprietary and not covered by
these licenses. "BFU", "BFU Electronics" and "BFU-KB56" are trademarks of BFU Electronics LTD; see [TRADEMARKS.md](TRADEMARKS.md)
for how you may and may not use them.

## Community and contact

- **YouTube:** [Brain From Ukraine](https://www.youtube.com/@brainfromukraine) — videos about BFU-KB56, live builds and other
  electronics projects.
- **Discord:** [join the server](https://discord.gg/zpVgjRxdQJ) to ask questions and share what you build.
- **Bugs and firmware or protocol questions:** please open an issue in this repository.
- **Business:** BFU Electronics LTD · [contact@bfu-electronics.com](mailto:contact@bfu-electronics.com)
