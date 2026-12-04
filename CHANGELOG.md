# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses
[Semantic Versioning](https://semver.org/). The I2C protocol has its own version, reported by the
`VER_MAJOR` / `VER_MINOR` registers; it is 1.1 since firmware 1.1.0.

## [Unreleased]

### Added

- ESP32-S3 flasher (`tools/esp32-flasher`): an Arduino sketch that updates the keyboard through J1 over I2C,
  programs a blank chip over SWD and checks every key. It writes the vector table last, so an update that
  stops halfway leaves the chip in the ROM bootloader. The keyboard build writes its `firmware.h`.

### Removed

- The NUCLEO-G071RB stand-in build (`nucleo` preset, demo phrase and UART event log). The keyboard firmware
  is functionally unchanged; it only loses the unused start-up banner string.
- The Renode emulation tests and the browser simulator, which were internal development tools. The unit tests
  remain and run in CI.

## [1.1.1] - 2026-11-11

### Fixed

- Space bar: an extra space (and a restarted auto-repeat) when the second half of the bar was pressed while
  the first was held. The long cap rocks and opens both of its parallel switches for a few milliseconds.
  The Space release now counts only after 30 ms with both switches open; the press still counts after 5 ms,
  and all other keys keep 5 ms both ways. Two Space taps less than 30 ms apart count as one (a finger needs
  longer than that). No protocol change (still 1.1).
- Auto-repeat never fires while the held key is physically open: no repeat after the finger is lifted (during
  the release debounce; before, a release could be followed by one extra repeat about half the time with the
  default rate, more with fast rates), and during a rocking gap of the Space cap the repeat just pauses.

## 1.1.0 - 2026-11-11 (internal, not published)

### Added

- Backlight control for the per-key LEDs of board rev G, on Fn + the sun key (UA/EN):
  a tap (under 400 ms) switches the backlight off, or back on at the last brightness;
  holding the key changes the brightness smoothly, about 2 s from the lowest level to full;
  each new hold goes the other way (brighter, then dimmer, then brighter); the ramp stops at both ends
  and never switches the light off. A hold that starts with the light off always brightens from the lowest level.
- 63 brightness levels on a gamma 2.2 curve (PWM duty 1 to 255), so the low end changes evenly to the eye.

### Changed

- The backlight event (special code 0x22) is sent when the key is released, after the change, instead of
  on press. Protocol version 1.1 (`VER_MINOR` = 1).
- A host write to `BACKLIGHT` is applied as is; the key then continues from the nearest level.
- Power-on default: backlight off, remembered level 46 (duty 128 = 50 %). The level is not stored in flash.

## 1.0.2 - 2026-11-07 (internal, not published)

### Changed

- Row 3 follows the printed key caps: the up arrow is now at column 10 (key 46) and the dot / slash key at
  column 11 (key 47), in every layer. Fn + up arrow (Page Up) moved with it.

### Fixed

- The firmware now sets the vector table address and maps main flash at 0x0 on start-up, so it also runs
  correctly when started by the ST system bootloader's Go command after an update over I2C.

## [1.0.1] - 2026-10-25

First public release.

### Fixed

- I2C: the interrupt handler now services a received byte and STOP before a new address match. Previously, if
  the interrupt was serviced later than a repeated START plus the address byte (about 26 µs at 400 kHz), the
  register pointer byte and the new address were pending together and the read started from the old register.
- `STATUS`: the FIFO overflow flag is now cleared only by a read that actually returns the `STATUS` byte. A
  one-byte read of register `0x02` prefetched `STATUS` without sending it and cleared the flag.

### Added

- Regression scenarios for both fixes in the full-system emulation (`isr:40000`, `status_preload`).
- The firmware version is printed in the NUCLEO start-up log.

## 1.0.0 - 2026-10-25 (internal, not published)

Initial firmware: 5 × 12 matrix scan with 5 ms debounce, UA / EN / Fn layouts, I2C protocol 1.0 with a
16-event FIFO and INT line, auto-repeat, Caps Lock, UA LED, backlight PWM, Stop mode with key and I2C
wake-up, jump to the ST system bootloader, NUCLEO-G071RB test build.

[1.1.1]: ../../releases/tag/v1.1.1
[1.0.1]: ../../releases/tag/v1.0.1
