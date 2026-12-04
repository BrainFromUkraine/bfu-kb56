<!-- SPDX-FileCopyrightText: 2026 BFU Electronics LTD -->
<!-- SPDX-License-Identifier: Apache-2.0 -->

# ESP32-S3 flasher

An Arduino sketch that turns any ESP32-S3 board into a layout editor, firmware updater and tester for BFU-KB56.
No ST-LINK is needed.

Keyboards ship with the firmware installed, so you only need this to change the layout, to install a newer
firmware version or to test a board.

- **Layout editor** (web page): change what any key types from a phone or computer, save it in the keyboard,
  export and import layouts as files, test every key live. The editor needs keyboard firmware 1.2.0 or later.
- **Update through J1** (`u`, or the web page): the same five wires as normal use. The keyboard jumps into the
  STM32 ROM bootloader, which takes the new firmware over I2C. About 3 seconds. Works with any released firmware
  version on the keyboard and keeps the saved layout; needs the default address 0x5E (JP3 open).
- **Program over SWD** (`f`): for a blank chip or one that does not answer on I2C. Uses the SWD pads J2.
- **Test the keyboard** (`k`, `t`, `s`): check every key with its switch and diode number, type text, scan
  the bus.

The firmware image is compiled into the sketch from `firmware.h`, the web page from `web_ui.h`.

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
| `f` | Program over SWD: erase, write, verify, run (the saved layout is kept) |
| `i` | Identify the chip over SWD |
| `k` | Check every key: switch and diode numbers ([map](../../docs/HARDWARE.md#switch-and-diode-map)), modifiers, bounce |
| `t` | Type test: pressed keys appear in the Serial Monitor |
| `s` | Scan the I2C bus |

## Web page

After start-up the board runs its own Wi-Fi network. Its name, `BFU-KB56-` and four characters, and the password
are printed with the menu in the Serial Monitor; the default password is `kb56setup` (change `WIFI_PASSWORD` at the
top of the sketch if other people are in range). Connect a phone or computer to it and open `http://192.168.4.1`.
No internet is needed.

- **Read from keyboard** shows the active layout. Pick the layer (UA, EN or Fn) and click a key to change what it
  types without and with Shift. The Caps Lock box is ticked by itself when the two characters are a lower- and
  upper-case letter.
- **Save to keyboard** writes the whole layout, checks it and reads it back. Changed keys are marked until they are
  saved.
- **Factory layout** erases your layout (press twice).
- **Export file** / **Import file** save and load a layout as a `.json` file.
- **Key test**: press the keys on the keyboard; each lights up on the page while it is held and gets a ✓ once it
  worked, and the typed text appears below. Works with any firmware version.
- **Firmware update** installs the firmware in this sketch, like `u`.

Shift, Fn, Ctrl, Alt and the language key are fixed and shown in grey.

The Wi-Fi transmitter runs at low power (8.5 dBm), enough for a phone or laptop within a few metres. Wi-Fi draws
its current in short pulses from the same 3V3 that powers the keyboard; at low power the backlight stays steady.

If an update over J1 stops halfway, nothing is lost: the ROM bootloader cannot be erased, and the flasher writes
the start of the firmware last, so until the very end the chip still starts in the bootloader. Power-cycle the
keyboard and send `u` again; it finds the bootloader by itself. In the rare case that the keyboard still does not
start (for example after a power cut during the erase step), program it over the SWD pads with `f`.
