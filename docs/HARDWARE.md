<!-- SPDX-FileCopyrightText: 2026 BFU Electronics LTD -->
<!-- SPDX-License-Identifier: CC-BY-4.0 -->

# BFU-KB56 Hardware Guide

Everything you need to connect, configure and flash the BFU-KB56 keyboard module.

> The board design files (schematic, PCB layout, BOM) are not part of this repository.
> This guide documents the board's external interface only.

![Back of the BFU-KB56 rev G board: J1 connector, SWD pads J2, jumpers JP1 to JP4](img/bfu-kb56-bottom.jpg)

*Back of the board (rev G): host connector J1 at the top, SWD pads J2 at the bottom, jumpers JP1–JP4 and the
pinout printed next to them.*

## At a glance

| | |
|---|---|
| Keys | 56, in a 5 × 12 matrix with a diode per key (no ghosting) |
| Layouts | Ukrainian (ЙЦУКЕН with ґ, є, і, ї, ʼ, ₴) and English (QWERTY), plus an Fn layer |
| Microcontroller | STM32G030K6T6 (Cortex-M0+, 32 KB flash, 8 KB RAM) |
| Interface | I2C slave, 100/400 kHz, address 0x5E (0x5D with JP3 bridged), active-low INT line |
| Supply | 3.3–5 V via J1 (on-board 3.3 V LDO; do not exceed 5.5 V) |
| Logic levels | 3.3 V; SDA, SCL and INT are open-drain and 5 V tolerant |
| Protection | ESD protection (TVS array) on SDA, SCL and INT |
| Indicator | UA layout LED |
| Board size | 100 × 50 mm, four M2 mounting holes, 3.5 mm from each edge (93 × 43 mm pitch) |

## Connector J1 — host

JST SH, 1.0 mm pitch, 5 pins, side entry (mating cable: JST SHR-05V-S housing, or any ready-made SH 5-pin
cable). J1 sits on the back of the board, centred on the top edge.

| Pin | Signal | Notes |
|---|---|---|
| 1 | GND | |
| 2 | VCC | 3.3–5 V |
| 3 | SDA | I2C data |
| 4 | SCL | I2C clock |
| 5 | INT | Active low, open-drain. Low while events are waiting |

## Solder jumpers (back side)

| Jumper | Default | Function |
|---|---|---|
| JP1, JP2 | **Fitted** (0 Ω 0805 resistor) | Connect the on-board 4.7 kΩ pull-ups on SDA and SCL. To disconnect them (e.g. when several devices share the bus and the total pull-up would be too strong) remove the 0 Ω resistor with a soldering iron. Solder it back, or bridge the pads with a blob of solder, to reconnect |
| JP3 | Open | I2C address. Open = **0x5E**, bridged = **0x5D**. Read once at power-up |
| JP4 | **0 Ω on pads 1–2** | Backlight supply, a single 0805 0 Ω resistor on three pads. 1–2 = from the on-board 3.3 V (white LEDs). Move it to 2–3 = from VCC of J1: a brighter backlight with a 5 V supply (see [Per-key backlight](#per-key-backlight)), and needed for UV or blue LEDs (Vf above 3 V). The two positions share pad 2, so 3.3 V and VCC can never be joined |

The on-board pull-ups (SDA, SCL and INT) are fed from 3.3 V through a Schottky diode. A host with its own pull-ups to
5 V is therefore safe: they cannot push current back into the keyboard's 3.3 V supply. Because of the diode, the
lines idle at about 3.0 V when only the on-board pull-ups are used, above the input-high level of 3.3 V hosts (about 2.5 V).

## Wiring examples

### ESP32 (3.3 V)

| Keyboard J1 | ESP32 |
|---|---|
| 1 GND | GND |
| 2 VCC | 3V3 |
| 3 SDA | GPIO 21 (or any) |
| 4 SCL | GPIO 22 (or any) |
| 5 INT | Any input GPIO |

No external pull-ups are needed with JP1/JP2 fitted. Cable lengths up to 30 cm work at 400 kHz with the
on-board pull-ups alone; use 100 kHz for longer cables or many devices on the bus.

### Raspberry Pi

| Keyboard J1 | Raspberry Pi (40-pin header) |
|---|---|
| 1 GND | pin 6, GND |
| 2 VCC | pin 1, 3V3 |
| 3 SDA | pin 3, GPIO 2 (SDA1) |
| 4 SCL | pin 5, GPIO 3 (SCL1) |
| 5 INT | pin 7, GPIO 4 (or any input) |

Enable I2C (`sudo raspi-config` → Interface Options → I2C); `i2cdetect -y 1` should show `5e`.

The keyboard holds SCL low for a few microseconds per byte (clock stretching), and up to about 60 µs on the first
byte after a wake-up from Stop. The I2C hardware of Raspberry Pi 4 and older models handles clock stretching
badly. If reads fail or return garbage, use the software I2C driver, which supports clock stretching, for example
in `/boot/firmware/config.txt` (`/boot/config.txt` on older systems):

```
dtoverlay=i2c-gpio,bus=3,i2c_gpio_sda=23,i2c_gpio_scl=24
```

and connect SDA and SCL to GPIO 23 and 24 (header pins 16 and 18). The keyboard then appears on `/dev/i2c-3`
(`i2cdetect -y 3`). Clearing the `SLEEP` bit in `CONFIG` also removes the longer stretch after a wake-up; the
setting is not stored, so write it again after every power-up.

### 5 V host (Arduino Uno, etc.)

Power the keyboard from 5 V. The on-board pull-ups idle at about 3.0 V, which is below the input-high level of a
5 V AVR's I2C pins (0.7 × VCC = 3.5 V), so add 4.7 kΩ pull-ups to 5 V on SDA and SCL at the host.
JP1/JP2 can stay fitted; the 5 V pull-ups do not back-feed the keyboard. All keyboard I/O on J1 is
5 V tolerant. INT also idles at about 3.0 V, right at the input-high threshold of a 5 V AVR pin, so enable the
internal pull-up on the host (`pinMode(INT_PIN, INPUT_PULLUP)`). The AVR `Wire` buffer is 32 bytes: read at most
4 events per transaction.

### Several devices on one bus

Make sure only one set of pull-ups is active (roughly 2.2–10 kΩ total), and give each keyboard a unique address
with JP3 (two keyboards maximum per bus).

## SWD pads J2 — programming

Five 2.54 mm pads on the back, for a pogo-pin clip or test probes:

| J2 pad | Signal |
|---|---|
| 1 | 3V3 |
| 2 | SWDIO |
| 3 | SWCLK |
| 4 | NRST |
| 5 | GND |

Connect an ST-LINK, or an ESP32-S3 with the [flasher sketch](../tools/esp32-flasher), to these pads and flash as
described in the [README](../README.md#updating-the-firmware).

Both OpenOCD and STM32CubeProgrammer connect **under reset** (NRST), so the firmware's sleep mode does not get in
the way. If NRST is not connected, power the keyboard while holding any key and start flashing immediately.

## Firmware update over I2C

Writing `[0x20, 0xB0, 0xA5]` restarts the keyboard into the STM32 ROM bootloader, which accepts new firmware over
I2C (ST AN4221 protocol). The bootloader lives in ROM and cannot be erased, so the keyboard cannot be bricked: in
the worst case it can always be re-flashed over SWD. See [PROTOCOL.md](PROTOCOL.md#bootloader).

The [ESP32-S3 flasher](../tools/esp32-flasher) does the whole update through J1 (command `u`): jump, erase,
write, verify and start, in about 3 seconds. It erases flash pages 0–14 only, so the saved layout in page 15
(`0x08007800`) stays. A full chip erase with STM32CubeProgrammer or OpenOCD removes the layout; the keyboard then
uses the built-in one.

## Switch and diode map

The key check of the [ESP32-S3 flasher](../tools/esp32-flasher) (command `k`) names every key by its switch and
diode, for example `SW23 D23`. Use these maps to find them on the board.

- Every key has the same number for its switch and its diode: SW*n* on the top, D*n* on the back.
- Space has two switches, SW53 and SW57, which share diode D53.
- The numbers printed next to the switches on the top are the switch numbers.
- D57 is the UA layout LED.

**Top (switches):**

![Top of the board with switch numbers SW1 to SW57](img/bfu-kb56-map-top.png)

**Back (diodes), seen from the back:**

![Back of the board with diode numbers D1 to D56](img/bfu-kb56-map-bottom.png)

## Power consumption

Design estimates at 3.3 V:

| State | Current |
|---|---|
| Sleep (Stop 1), UA LED off | ≈ 12 µA |
| Sleep, UA LED on | ≈ 0.56 mA |

The LED can be switched off from the host (`LED` register, `0x09`) for battery-powered devices.

### Per-key backlight

57 white 0603 LEDs, one under every switch (two under Space), each with its own 470 Ω resistor.
PB8 (TIM16 PWM, 3.9 kHz) drives Q1, which turns on the high-side switch Q2; the LED cathodes go to GND
through their resistors. Fn + sun: tap = on/off, hold = brightness up or down (alternating), see PROTOCOL.

By default (JP4 on pads 1–2) the LEDs run from the on-board 3.3 V at about 1.2 mA each. With a 5 V supply the
backlight can be made about 3–4 times brighter: move the 0 Ω resistor of JP4 to pads 2–3 with a soldering iron.
The LEDs then run from VCC at about 4.5 mA each, and the board draws up to about 260 mA from the host's 5 V at full
brightness, so the host's supply must be able to deliver it. Every part on the board is rated for this.

| Backlight (calculated, typical LED) | Per LED | Board total |
|---|---|---|
| JP4 = 3.3 V, 100 % | ≈ 1.2 mA | ≈ 75 mA from VCC (LEDs + 3.3 mA gate pull-up R10) |
| JP4 = 3.3 V, VCC from a 3.3 V host | ≈ 1.0 mA | ≈ 65 mA |
| JP4 = VCC = 5 V, 100 % | ≈ 4.5 mA | ≈ 260 mA from the host's 5 V. All parts are rated for 100 %; lower the brightness if the host's 5 V supply cannot deliver this |
| Off | 0 | 0 mA for the LEDs; the keyboard can sleep again |

The keyboard never enters Stop while the backlight is on (the PWM would stop).
