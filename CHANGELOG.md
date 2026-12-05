# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[Semantic Versioning](https://semver.org/). The I2C protocol has its own version, reported by the
`VER_MAJOR` / `VER_MINOR` registers: 1.0 in firmware 1.0.1, 1.1 in firmware 1.1.1, 1.2 from firmware 1.2.0.

## [Unreleased]

## [1.2.0] - 2026-12-05

### Added

- User key map: every key except Shift, Fn, Ctrl, Alt and the language key can type any Unicode character, an
  arrow, Home, End, Page Up, Page Down or F1–F12, separately in each of the six layers (UA, EN and Fn, each with
  and without Shift). The key map is saved in the last flash page with a CRC and survives power-off; a damaged or
  missing one falls back to the built-in layout.
- Caps Lock works for letters of any alphabet: each key of the key map says whether it is a letter.
- Layout editor in the ESP32-S3 flasher: the board starts its own Wi-Fi network with a web page at
  `http://192.168.4.1` to edit, save, export and import layouts, restore the factory layout, test every key live
  and update the firmware.

### Changed

- Protocol 1.2 (`VER_MINOR` = 2): new registers `KEYMAP` (0x0B), `KM_LAYER` (0x30), `KM_POS` (0x31) and
  `KM_DATA` (0x32), and the key map commands 0x4B, 0x53 and 0x44. Hosts written for 1.0 and 1.1 keep working.
- The ESP32-S3 flasher erases only the firmware pages, over I2C and over SWD, so a firmware update keeps the
  saved layout.

## [1.1.1] - 2026-12-04

### Added

- Per-key backlight control on Fn + the language key (marked with a sun): a tap (under 400 ms) switches the
  backlight off, or back on at the last brightness; holding the key changes the brightness smoothly, about 2 s
  from the lowest level to full. Each new hold goes the other way, the ramp stops at both ends and never
  switches the light off, and a hold that starts with the light off always brightens from the lowest level.
- 63 brightness levels on a gamma 2.2 curve (PWM duty 1 to 255), so the low end changes evenly to the eye.
- ESP32-S3 flasher (`tools/esp32-flasher`): an Arduino sketch that updates the keyboard through J1 over I2C,
  programs a blank chip over SWD and checks every key. It writes the vector table last, so an update that
  stops halfway leaves the chip in the ROM bootloader. The keyboard build writes its `firmware.h`.

### Changed

- Protocol 1.1 (`VER_MINOR` = 1): the backlight event (special code 0x22) is sent when the key is released,
  after the change, instead of on press.
- A host write to `BACKLIGHT` is applied as is; the key then continues from the nearest level.
- Power-on default: backlight off, remembered level 46 (duty 128 = 50 %). The level is not stored in flash.
- Row 3 follows the printed key caps: the up arrow is at column 10 (key 46) and the dot / slash key at
  column 11 (key 47), in every layer. Fn + up arrow (Page Up) moved with it.

### Fixed

- Space bar: no extra space when the second half of the bar is pressed while the first is held. The long cap
  rocks and opens both of its parallel switches for a few milliseconds, so the Space release now counts only
  after 30 ms with both switches open; the press still counts after 5 ms, and all other keys keep 5 ms both
  ways.
- Auto-repeat never fires while the held key is physically open, so no repeat follows the release of a key.
- The firmware runs correctly when started by the ST system bootloader's Go command after an update over I2C.

## [1.0.1] - 2026-10-25

First public release: 5 × 12 matrix scan with 5 ms debounce, UA / EN / Fn layouts, I2C protocol 1.0 with a
16-event FIFO and INT line, auto-repeat, Caps Lock, UA LED, backlight PWM, Stop mode with key and I2C wake-up,
and a command to jump to the ST system bootloader.

[Unreleased]: ../../compare/v1.2.0...HEAD
[1.2.0]: ../../releases/tag/v1.2.0
[1.1.1]: ../../releases/tag/v1.1.1
[1.0.1]: ../../releases/tag/v1.0.1
