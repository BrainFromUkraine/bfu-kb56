<!-- SPDX-FileCopyrightText: 2026 BFU Electronics LTD -->
<!-- SPDX-License-Identifier: Apache-2.0 -->

# ESP32-S3 flasher

An Arduino sketch that turns any ESP32-S3 board into a firmware updater and tester for BFU-KB56.
No ST-LINK is needed.

Keyboards ship with the firmware installed, so you only need this to install a newer firmware version or to test
a board.

- **Update through J1** (`u`): the same five wires as normal use. The keyboard jumps into the STM32 ROM
  bootloader, which takes the new firmware over I2C. About 3 seconds. Works with any released firmware
  version on the keyboard; needs the default address 0x5E (JP3 open).
- **Program over SWD** (`f`): for a blank chip or one that does not answer on I2C. Uses the SWD pads J2.
- **Test the keyboard** (`k`, `t`, `s`): check every key with its switch and diode number, type text, scan
  the bus.

The firmware image is compiled into the sketch from `firmware.h`.

## Get firmware.h

- **Easiest:** download `bfu-kb56-esp32-flasher-<version>.zip` from the
  [latest release](https://github.com/BrainFromUkraine/bfu-kb56/releases/latest). It holds this sketch with
  `firmware.h` for that release.
- **From source:** build the keyboard firmware ([README](../../README.md#building)). Every build writes
  `firmware.h` next to this sketch, with the image, its version and its CRC32.

## Wiring

| ESP32-S3 | Keyboard | Needed for |
|---|---|---|
| GND | J1 pin 1 GND | all |
| 3V3 | J1 pin 2 VCC | all |
| GPIO 8 | J1 pin 3 SDA | all |
| GPIO 9 | J1 pin 4 SCL | all |
| GPIO 7 | J1 pin 5 INT | key tests |
| GPIO 4 | J2 pad 3 SWCLK | SWD only |
| GPIO 5 | J2 pad 2 SWDIO | SWD only |
| GPIO 6 | J2 pad 4 NRST | SWD only |
| GND | J2 pad 5 GND | SWD only |

J2 pad 1 (3V3) stays unconnected: the keyboard is powered through J1.

## Upload and use

1. Install the ESP32 boards package in the Arduino IDE (Espressif, version 3.x).
2. Open `esp32-flasher.ino` and select the board **ESP32S3 Dev Module**.
   With the board's USB-to-serial port (CH343 and similar), set **USB CDC On Boot: Disabled**;
   with the ESP32-S3's native USB port, set it to **Enabled**.
3. Upload, then open the Serial Monitor at **115200** baud.
4. Send one letter:

| Command | Action |
|---|---|
| `u` | Update through J1 (I2C) |
| `f` | Program over SWD: erase, write, verify, run |
| `i` | Identify the chip over SWD |
| `k` | Check every key: switch and diode numbers ([map](../../docs/HARDWARE.md#switch-and-diode-map)), modifiers, bounce |
| `t` | Type test: pressed keys appear in the Serial Monitor |
| `s` | Scan the I2C bus |

If an update over J1 stops halfway, nothing is lost: the ROM bootloader cannot be erased, and the flasher writes
the start of the firmware last, so until the very end the chip still starts in the bootloader. Power-cycle the
keyboard and send `u` again; it finds the bootloader by itself. In the rare case that the keyboard still does not
start (for example after a power cut during the erase step), program it over the SWD pads with `f`.
