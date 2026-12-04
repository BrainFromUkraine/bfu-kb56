// SPDX-FileCopyrightText: 2026 BFU Electronics LTD
// SPDX-License-Identifier: Apache-2.0
//
// BFU-KB56 flasher for ESP32-S3
// Turns an ESP32-S3 board into a firmware updater and tester for the BFU-KB56 keyboard:
//  - 'u' updates the keyboard through J1 alone: the keyboard firmware jumps into the ST ROM bootloader,
//    which takes the new image over I2C (ST AN4221). Works with any released keyboard firmware.
//  - 'f' programs it over SWD (pads J2): connect under reset, erase, program, verify, run.
//    Use this for a blank or unresponsive chip.
//  - 'k', 't', 's' test the keyboard over I2C.
// The firmware image comes from firmware.h, which the keyboard build writes next to this sketch.
//
// Arduino IDE: board "ESP32S3 Dev Module", USB CDC On Boot = Disabled (when using the CH343 "COM" port).
// Serial Monitor: 115200, line ending any.
//
// Wi-Fi: the board starts its own network (name and password in the Serial Monitor menu).
// Connect a phone or PC to it and open http://192.168.4.1 to change the keyboard layout or update the firmware.
//
// Wiring (ESP32-S3 -> keyboard):
//   GPIO4 -> J2 pad 3 SWCLK      3V3   -> J1 pin 2 VCC
//   GPIO5 -> J2 pad 2 SWDIO      GND   -> J1 pin 1 GND
//   GPIO6 -> J2 pad 4 NRST       GPIO8 -> J1 pin 3 SDA
//   GND   -> J2 pad 5 GND        GPIO9 -> J1 pin 4 SCL
//   J2 pad 1 (3V3): not used     GPIO7 -> J1 pin 5 INT

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include "driver/gpio.h"
#include "esp_mac.h"
#include "firmware.h"
#include "web_ui.h"

// Wi-Fi network of the web page. Change the password if other people are in range.
static const char *WIFI_PASSWORD = "kb56setup";                        // 8+ characters

// Log output: goes to the Serial Monitor, and during a web request also into a buffer for the page.
class LogOut : public Print {
public:
  String buf;
  bool capture = false;
  size_t write(uint8_t c) override {
    Serial.write(c);
    if (capture && buf.length() < 16000) buf += (char)c;
    return 1;
  }
  size_t write(const uint8_t *b, size_t n) override { for (size_t i = 0; i < n; i++) write(b[i]); return n; }
};
static LogOut out;

static const gpio_num_t PIN_SWCLK = GPIO_NUM_4;
static const gpio_num_t PIN_SWDIO = GPIO_NUM_5;
static const gpio_num_t PIN_NRST  = GPIO_NUM_6;
static const int PIN_INT = 7, PIN_SDA = 8, PIN_SCL = 9;
static const uint8_t KB_ADDR = 0x5E;

// ---------------------------------------------------------------- SWD bit level (CMSIS-DAP timing)
// SWCLK idles high. The host changes SWDIO while SWCLK is low; the target samples on the rising edge.
// The target drives SWDIO after the rising edge; the host samples it while SWCLK is low.
static inline void dly() { delayMicroseconds(2); }                       // ~100-200 kHz, safe with 20 cm wires
static inline void clkCycle() { gpio_set_level(PIN_SWCLK, 0); dly(); gpio_set_level(PIN_SWCLK, 1); dly(); }
static inline void swdWriteBit(uint32_t b) {
  gpio_set_level(PIN_SWDIO, b & 1); gpio_set_level(PIN_SWCLK, 0); dly(); gpio_set_level(PIN_SWCLK, 1); dly();
}
static inline uint32_t swdReadBit() {
  gpio_set_level(PIN_SWCLK, 0); dly(); uint32_t b = gpio_get_level(PIN_SWDIO); gpio_set_level(PIN_SWCLK, 1); dly();
  return b;
}
static inline void dioOut() { gpio_set_direction(PIN_SWDIO, GPIO_MODE_OUTPUT); }
static inline void dioIn()  { gpio_set_direction(PIN_SWDIO, GPIO_MODE_INPUT); }
static inline uint32_t parity32(uint32_t v) { return __builtin_popcount(v) & 1; }

enum { ACK_OK = 1, ACK_WAIT = 2, ACK_FAULT = 4, ERR_PARITY = 8 };
static uint8_t lastAck = 0;

// One SWD transfer. ap: 0 = DP, 1 = AP. addr: register address (0x0, 0x4, 0x8, 0xC).
static uint8_t swdXfer(int ap, int rnw, uint8_t addr, uint32_t *data) {
  uint8_t req = (ap & 1) | ((rnw & 1) << 1) | (((addr >> 2) & 3) << 2);
  uint8_t hdr = 1 | (req << 1) | (parity32(req) << 5) | (1 << 7);       // start, APnDP, RnW, A2, A3, parity, stop 0, park 1
  for (int retry = 0; retry < 200; retry++) {
    dioOut();
    for (int i = 0; i < 8; i++) swdWriteBit(hdr >> i);
    dioIn(); clkCycle();                                                // turnaround
    uint8_t ack = swdReadBit();
    ack |= swdReadBit() << 1;
    ack |= swdReadBit() << 2;
    if (ack == ACK_OK) {
      if (rnw) {
        uint32_t v = 0;
        for (int i = 0; i < 32; i++) v |= swdReadBit() << i;
        uint32_t p = swdReadBit();
        clkCycle();                                                     // turnaround back to host
        gpio_set_level(PIN_SWDIO, 0); dioOut();
        for (int i = 0; i < 8; i++) swdWriteBit(0);                            // idle cycles
        if (p != parity32(v)) return lastAck = ERR_PARITY;
        *data = v;
      } else {
        clkCycle();                                                     // turnaround back to host
        gpio_set_level(PIN_SWDIO, 0); dioOut();
        uint32_t v = *data;
        for (int i = 0; i < 32; i++) swdWriteBit(v >> i);
        swdWriteBit(parity32(v));
        for (int i = 0; i < 8; i++) swdWriteBit(0);
      }
      return lastAck = ACK_OK;
    }
    clkCycle();                                                         // WAIT, FAULT or no answer: no data phase
    gpio_set_level(PIN_SWDIO, 0); dioOut();
    for (int i = 0; i < 8; i++) swdWriteBit(0);
    if (ack != ACK_WAIT) return lastAck = ack;
  }
  return lastAck = ACK_WAIT;
}

static bool dpRead(uint8_t a, uint32_t *v)  { return swdXfer(0, 1, a, v) == ACK_OK; }
static bool dpWrite(uint8_t a, uint32_t v)  { return swdXfer(0, 0, a, &v) == ACK_OK; }
static bool apRead(uint8_t a, uint32_t *v)  { return swdXfer(1, 1, a, v) == ACK_OK; }
static bool apWrite(uint8_t a, uint32_t v)  { return swdXfer(1, 0, a, &v) == ACK_OK; }

// DP registers
static const uint8_t DP_IDCODE = 0x0, DP_ABORT = 0x0, DP_CTRLSTAT = 0x4, DP_SELECT = 0x8, DP_RDBUFF = 0xC;
// AHB-AP registers
static const uint8_t AP_CSW = 0x0, AP_TAR = 0x4, AP_DRW = 0xC;

static bool memRead(uint32_t addr, uint32_t *v) {
  uint32_t dummy;
  return apWrite(AP_TAR, addr) && apRead(AP_DRW, &dummy) && dpRead(DP_RDBUFF, v);   // AP reads are posted
}
static bool memWrite(uint32_t addr, uint32_t v) { return apWrite(AP_TAR, addr) && apWrite(AP_DRW, v); }

static const char *ackName(uint8_t a) {
  switch (a) { case ACK_OK: return "OK"; case ACK_WAIT: return "WAIT"; case ACK_FAULT: return "FAULT";
               case ERR_PARITY: return "parity error"; case 7: return "no response (line stuck high)";
               case 0: return "no response (line stuck low)"; default: return "unknown"; }
}
static bool fail(const char *what) {
  out.printf("  ERROR: %s (ACK: %s)\n", what, ackName(lastAck));
  uint32_t v = 0x1E; swdXfer(0, 0, DP_ABORT, &v);                     // clear sticky errors for the next try
  return false;
}

// ---------------------------------------------------------------- target control
static void nrst(bool low) { gpio_set_level(PIN_NRST, low ? 0 : 1); }   // open drain: 1 = released

static bool swdLineInit() {
  gpio_set_level(PIN_SWDIO, 1); dioOut();
  for (int i = 0; i < 60; i++) swdWriteBit(1);                                 // line reset
  const uint16_t jtag2swd = 0xE79E;
  for (int i = 0; i < 16; i++) swdWriteBit(jtag2swd >> i);
  for (int i = 0; i < 60; i++) swdWriteBit(1);                                 // line reset
  for (int i = 0; i < 8; i++) swdWriteBit(0);                                  // idle
  uint32_t id;
  if (!dpRead(DP_IDCODE, &id)) return fail("cannot read DPIDR: check SWDIO, SWCLK, GND and the keyboard supply");
  out.printf("  DPIDR = 0x%08lX %s\n", (unsigned long)id, id == 0x0BC11477 ? "(Cortex-M0+, OK)" : "(unexpected, continuing)");
  if (!dpWrite(DP_ABORT, 0x1E)) return fail("ABORT");
  if (!dpWrite(DP_SELECT, 0)) return fail("SELECT");
  if (!dpWrite(DP_CTRLSTAT, 0x50000000)) return fail("CTRL/STAT power-up");
  for (int i = 0; i < 100; i++) {
    uint32_t cs;
    if (!dpRead(DP_CTRLSTAT, &cs)) return fail("CTRL/STAT read");
    if ((cs & 0xA0000000) == 0xA0000000) {
      if (!apWrite(AP_CSW, 0x23000002)) return fail("CSW");               // 32-bit access, no auto-increment
      return true;
    }
    delay(1);
  }
  return fail("debug power-up not acknowledged");
}

static const uint32_t DHCSR = 0xE000EDF0, DEMCR = 0xE000EDFC, DBGMCU_IDCODE = 0x40015800;

static bool connectAndHalt() {
  out.println("1) Connecting under reset (NRST = 0)...");
  nrst(true); delay(20);
  bool underReset = swdLineInit() && memWrite(DHCSR, 0xA05F0003) && memWrite(DEMCR, 0x00000001);
  nrst(false); delay(30);
  if (!underReset) {
    out.println("  Connect under reset failed, trying without reset...");
    if (!swdLineInit()) return false;
    if (!memWrite(DHCSR, 0xA05F0003)) return fail("halt");
  }
  uint32_t dh = 0;
  if (!memRead(DHCSR, &dh)) return fail("DHCSR read");
  if (!(dh & (1UL << 17))) {                                            // S_HALT
    memWrite(DHCSR, 0xA05F0003); delay(5);
    if (!memRead(DHCSR, &dh) || !(dh & (1UL << 17))) return fail("core did not halt");
  }
  out.println("  Core halted: OK");
  uint32_t idc = 0;
  if (!memRead(DBGMCU_IDCODE, &idc)) return fail("DBGMCU_IDCODE");
  out.printf("  DEV_ID = 0x%03lX, REV_ID = 0x%04lX %s\n", (unsigned long)(idc & 0xFFF), (unsigned long)(idc >> 16),
                (idc & 0xFFF) == 0x466 ? "(STM32G030/G031/G041: OK)" : "(NOT an STM32G03x!)");
  return (idc & 0xFFF) == 0x466;
}

static void releaseTarget() {
  memWrite(DEMCR, 0); memWrite(DHCSR, 0xA05F0000);                     // no vector catch, debug off
  dpWrite(DP_CTRLSTAT, 0);                                              // drop debug power request
  dioIn(); gpio_set_direction(PIN_SWCLK, GPIO_MODE_INPUT);              // let go of the SWD lines
  nrst(true); delay(20); nrst(false);                                   // clean hardware reset -> firmware starts
  delay(10);
  gpio_set_direction(PIN_SWCLK, GPIO_MODE_OUTPUT); gpio_set_level(PIN_SWCLK, 1);
}

// ---------------------------------------------------------------- STM32G0 flash (RM0454)
static const uint32_t TGT_FLASH_BASE = 0x08000000, TGT_PAGE_SIZE = 2048;
static const uint8_t  TGT_FW_PAGES = 15;                               // pages 0..14; page 15 keeps the user keymap
static const uint32_t FLASH_R = 0x40022000;
static const uint32_t F_ACR = FLASH_R + 0x00, F_KEYR = FLASH_R + 0x08, F_SR = FLASH_R + 0x10, F_CR = FLASH_R + 0x14;
static const uint32_t SR_BSY = (1UL << 16) | (1UL << 18);              // BSY1 | CFGBSY
static const uint32_t SR_ERR = 0x0000C3FA;                             // OPERR PROGERR WRPERR PGAERR SIZERR PGSERR MISSERR FASTERR RDERR OPTVERR
static const uint32_t CR_PG = 1UL << 0, CR_PER = 1UL << 1, CR_STRT = 1UL << 16, CR_LOCK = 1UL << 31;
static const int CR_PNB_POS = 3;
static_assert(FW_LEN <= TGT_FW_PAGES * TGT_PAGE_SIZE, "firmware must leave the keymap page free");

static bool flashWait(uint32_t timeoutMs, const char *what, bool checkErrors = true) {
  uint32_t t0 = millis(), sr = 0;
  do {
    if (!memRead(F_SR, &sr)) return fail("FLASH_SR read");
    if (!(sr & SR_BSY)) break;
  } while (millis() - t0 < timeoutMs);
  if (sr & SR_BSY) { out.printf("  ERROR: %s: flash busy, timeout\n", what); return false; }
  if (checkErrors && (sr & SR_ERR)) { out.printf("  ERROR: %s: FLASH_SR = 0x%08lX\n", what, (unsigned long)sr); memWrite(F_SR, 0xC3FB); return false; }
  return true;
}

static bool flashUnlock() {
  uint32_t cr;
  if (!memRead(F_CR, &cr)) return fail("FLASH_CR read");
  if (cr & CR_LOCK) {
    if (!memWrite(F_KEYR, 0x45670123) || !memWrite(F_KEYR, 0xCDEF89AB)) return fail("FLASH_KEYR");
    if (!memRead(F_CR, &cr)) return fail("FLASH_CR read");
    if (cr & CR_LOCK) { out.println("  ERROR: flash did not unlock"); return false; }
  }
  if (!flashWait(100, "before operation", false)) return false;
  return memWrite(F_SR, 0xC3FB) ? true : fail("FLASH_SR clear");        // clear stale error flags
}

static bool flashEraseFirmware() {
  out.printf("2) Erasing pages 0..%u (the user keymap in page %u is kept)...\n", TGT_FW_PAGES - 1, TGT_FW_PAGES);
  if (!flashUnlock()) return false;
  for (uint32_t pg = 0; pg < TGT_FW_PAGES; pg++) {
    const uint32_t cr = CR_PER | (pg << CR_PNB_POS);
    if (!memWrite(F_CR, cr) || !memWrite(F_CR, cr | CR_STRT)) return fail("page erase start");
    if (!flashWait(200, "page erase")) { out.printf("  at page %lu\n", (unsigned long)pg); return false; }
  }
  memWrite(F_CR, 0);
  uint32_t w0, w1;                                                      // quick check: first and last word erased
  if (!memRead(TGT_FLASH_BASE, &w0) || !memRead(TGT_FLASH_BASE + TGT_FW_PAGES * TGT_PAGE_SIZE - 4, &w1)) return fail("read after erase");
  if (w0 != 0xFFFFFFFF || w1 != 0xFFFFFFFF) { out.println("  ERROR: flash not blank after erase (read protection?)"); return false; }
  out.println("  Erased: OK");
  return true;
}

static uint32_t fwWord(uint32_t off) {                                  // little-endian word, 0xFF padding past the end
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= (uint32_t)(off + i < FW_LEN ? FW_BIN[off + i] : 0xFF) << (8 * i);
  return v;
}

static bool flashProgram() {
  out.printf("3) Programming %lu bytes...\n", (unsigned long)FW_LEN);
  if (!flashUnlock()) return false;
  if (!memWrite(F_CR, CR_PG)) return fail("PG");
  uint32_t total = (FW_LEN + 7) & ~7UL;                                 // double-word programming
  for (uint32_t off = 0; off < total; off += 8) {
    if (!memWrite(TGT_FLASH_BASE + off, fwWord(off)) || !memWrite(TGT_FLASH_BASE + off + 4, fwWord(off + 4)))
      return fail("word write");
    if (!flashWait(50, "programming")) { out.printf("  at address 0x%08lX\n", (unsigned long)(TGT_FLASH_BASE + off)); return false; }
    if ((off & 1023) == 0) out.printf("  %3lu%%\r\n", (unsigned long)(off * 100 / total));
  }
  memWrite(F_CR, 0);
  out.println("  Programmed: OK");
  return true;
}

static bool flashVerify() {
  out.println("4) Verifying (reading back)...");
  uint32_t total = (FW_LEN + 7) & ~7UL, bad = 0;
  for (uint32_t off = 0; off < total; off += 4) {
    uint32_t v;
    if (!memRead(TGT_FLASH_BASE + off, &v)) return fail("flash read");
    if (v != fwWord(off)) {
      if (bad < 5) out.printf("  mismatch at 0x%08lX: read 0x%08lX, expected 0x%08lX\n", (unsigned long)(TGT_FLASH_BASE + off),
                                 (unsigned long)v, (unsigned long)fwWord(off));
      bad++;
    }
  }
  if (bad) { out.printf("  ERROR: %lu words do not match\n", (unsigned long)bad); return false; }
  out.println("  All words match: OK");
  return true;
}

static void finishFlash() {
  uint32_t acr;
  if (memRead(F_ACR, &acr)) memWrite(F_ACR, acr & ~(1UL << 16));       // clear EMPTY so the next reset boots from flash
  memWrite(F_CR, CR_LOCK);
}

static bool doFlash() {
  uint32_t t0 = millis();
  bool ok = connectAndHalt() && flashEraseFirmware() && flashProgram() && flashVerify();
  if (ok) finishFlash();
  out.println(ok ? "5) Reset, starting the firmware..." : "Releasing the keyboard...");
  releaseTarget();
  if (ok) out.printf("\n*** DONE: BFU-KB56 firmware v%s programmed in %.1f s ***\nSend 't' to test the keyboard.\n\n",
                        FW_VERSION, (millis() - t0) / 1000.0);
  else out.println("\n*** FAILED. Copy the whole log above when asking for help. ***\n");
  return ok;
}

static void doIdentify() {
  bool ok = connectAndHalt();
  if (ok) {
    uint32_t w0, w1;
    memRead(TGT_FLASH_BASE, &w0); memRead(TGT_FLASH_BASE + 4, &w1);
    out.printf("  flash[0..7] = %08lX %08lX %s\n", (unsigned long)w0, (unsigned long)w1, w0 == 0xFFFFFFFF ? "(blank)" : "");
  }
  releaseTarget();
}

// ---------------------------------------------------------------- keyboard test over I2C (J1)
static bool kbReg(uint8_t reg, uint8_t *v) {
  Wire.beginTransmission(KB_ADDR); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(KB_ADDR, (uint8_t)1) != 1) return false;
  *v = Wire.read(); return true;
}

static void doTest() {
  uint8_t id = 0, ma = 0, mi = 0;
  if (!kbReg(0x00, &id)) { out.println("The keyboard does not answer at I2C 0x5E: check SDA, SCL and the J1 cable."); return; }
  kbReg(0x01, &ma); kbReg(0x02, &mi);
  out.printf("BFU-KB56 found: ID 0x%02X %s, protocol %u.%u\n", id, id == 0x4B ? "(OK)" : "(unexpected)", ma, mi);
  out.println("Press keys: the characters appear here. Send anything to stop.");
  while (!Serial.available()) {
    if (digitalRead(PIN_INT) == HIGH) { delay(2); continue; }           // INT low = events waiting
    uint8_t n = 0;
    if (!kbReg(0x04, &n) || n == 0) { delay(2); continue; }
    if (n > 16) n = 16;
    Wire.beginTransmission(KB_ADDR); Wire.write(0x10); Wire.endTransmission(false);
    if (Wire.requestFrom(KB_ADDR, (uint8_t)(n * 8)) != n * 8) continue;
    for (uint8_t i = 0; i < n; i++) {
      uint8_t ev[8];
      for (uint8_t &b : ev) b = Wire.read();
      if (ev[0] != 1 && ev[0] != 3) continue;                           // press or auto-repeat
      if (ev[4]) Serial.write(ev + 4, strnlen((const char *)ev + 4, 4));
      else out.printf("[0x%02X]", ev[5]);
    }
  }
  while (Serial.available()) Serial.read();
  out.println("\nTest finished.");
}

static void doScan() {
  out.printf("I2C scan (SDA=GPIO%d, SCL=GPIO%d, INT=GPIO%d now = %d):\n", PIN_SDA, PIN_SCL, PIN_INT, digitalRead(PIN_INT));
  out.printf("  idle line levels: SDA=%d SCL=%d (both should be 1)\n", digitalRead(PIN_SDA), digitalRead(PIN_SCL));
  int found = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      out.printf("  0x%02X %s\n", a, a == 0x5E ? "<- BFU-KB56" : a == 0x56 ? "<- STM32 ROM bootloader (the firmware did not start)" : "");
      found++;
    }
  }
  if (!found) out.println("  nothing found");
}

// ---------------------------------------------------------------- update over I2C (J1 only): ST ROM bootloader, AN4221
static const uint8_t BL_ACK = 0x79, BL_NACK = 0x1F, BL_BUSY = 0x76;
static uint8_t blAddr = 0x56;
static const size_t BL_CHUNK = 64;                         // Wire buffer is 128 bytes; 64 + 2 framing bytes fits, multiple of 8

static bool blSend(const uint8_t *b, size_t n) {
  for (int tries = 0; tries < 20; tries++) {
    Wire.beginTransmission(blAddr); Wire.write(b, n);
    if (Wire.endTransmission() == 0) return true;
    delay(2);
  }
  return false;
}
static uint8_t blAck(uint32_t timeoutMs) {                // polls while the bootloader answers BUSY (no-stretch commands)
  uint32_t t0 = millis();
  do {
    if (Wire.requestFrom(blAddr, (uint8_t)1) == 1) {
      uint8_t a = Wire.read();
      if (a != BL_BUSY) return a;
    }
    delay(1);
  } while (millis() - t0 < timeoutMs);
  return BL_BUSY;
}
static bool blCmd(uint8_t cmd, uint32_t timeoutMs = 1000) {
  uint8_t b[2] = { cmd, (uint8_t)~cmd };
  return blSend(b, 2) && blAck(timeoutMs) == BL_ACK;
}
static bool blAddrPhase(uint32_t a) {
  uint8_t b[5] = { (uint8_t)(a >> 24), (uint8_t)(a >> 16), (uint8_t)(a >> 8), (uint8_t)a, 0 };
  b[4] = b[0] ^ b[1] ^ b[2] ^ b[3];
  return blSend(b, 5) && blAck(1000) == BL_ACK;
}
static bool blGetId(uint16_t *pid) {
  if (!blCmd(0x02)) return false;
  uint8_t b[3];
  if (Wire.requestFrom(blAddr, (uint8_t)3) != 3) return false;
  for (uint8_t &x : b) x = Wire.read();
  *pid = (uint16_t)(b[1] << 8 | b[2]);
  return b[0] == 1 && blAck(1000) == BL_ACK;
}
// No-stretch erase (AN4221). Over I2C the page count (N-1, MSB first) and its checksum are one frame with
// its own ACK; the page numbers (MSB first) and their checksum follow in a second frame.
static bool blErasePages(uint8_t first, uint8_t count) {
  if (!blCmd(0x45)) return false;
  uint8_t n[3] = { 0x00, (uint8_t)(count - 1), (uint8_t)(count - 1) };
  if (!blSend(n, 3) || blAck(1000) != BL_ACK) return false;
  uint8_t b[2 * 16 + 1]; size_t k = 0; uint8_t x = 0;
  for (uint8_t i = 0; i < count; i++) { b[k++] = 0; b[k++] = (uint8_t)(first + i); x ^= (uint8_t)(first + i); }
  b[k++] = x;
  return blSend(b, k) && blAck(10000) == BL_ACK;
}
static bool blMassErase() {
  if (!blCmd(0x45)) return false;
  uint8_t b[3] = { 0xFF, 0xFF, 0x00 };
  return blSend(b, 3) && blAck(10000) == BL_ACK;
}
static bool blRead(uint32_t addr, uint8_t *d, size_t len);

// Erases pages 0..14 and keeps the keymap page. If the bootloader refuses a page erase, the keymap page is read
// first, the whole chip is erased, and *restore is set: the caller writes kmPage back before the vector table.
static const uint32_t TGT_KM_ADDR = 0x08000000 + TGT_FW_PAGES * TGT_PAGE_SIZE;
static uint8_t kmPage[TGT_PAGE_SIZE];
static bool blEraseFirmware(bool *restore) {
  *restore = false;
  if (blErasePages(0, TGT_FW_PAGES)) return true;
  out.println("   page erase refused: saving the keymap page, then erasing the whole chip");
  for (uint32_t off = 0; off < TGT_PAGE_SIZE; off += BL_CHUNK)
    if (!blRead(TGT_KM_ADDR + off, kmPage + off, BL_CHUNK)) { out.println("   reading the keymap page failed, nothing was erased"); return false; }
  bool blank = true;
  for (uint8_t v : kmPage) if (v != 0xFF) { blank = false; break; }
  if (!blMassErase()) return false;
  *restore = !blank;
  return true;
}
static bool blWrite(uint32_t addr, const uint8_t *d, size_t len) {    // len 8..BL_CHUNK, multiple of 8
  if (!blCmd(0x32) || !blAddrPhase(addr)) return false;
  uint8_t b[BL_CHUNK + 2];
  b[0] = (uint8_t)(len - 1); uint8_t x = b[0];
  for (size_t i = 0; i < len; i++) { b[1 + i] = d[i]; x ^= d[i]; }
  b[1 + len] = x;
  return blSend(b, len + 2) && blAck(2000) == BL_ACK;
}
static bool blRead(uint32_t addr, uint8_t *d, size_t len) {           // len 1..BL_CHUNK
  if (!blCmd(0x11) || !blAddrPhase(addr)) return false;
  uint8_t b[2] = { (uint8_t)(len - 1), (uint8_t)~(len - 1) };
  if (!blSend(b, 2) || blAck(1000) != BL_ACK) return false;
  if (Wire.requestFrom(blAddr, (uint8_t)len) != len) return false;   // the bootloader sends all bytes in one read transfer
  for (size_t i = 0; i < len; i++) d[i] = Wire.read();
  return true;
}
static bool blGo(uint32_t addr) { return blCmd(0x21) && blAddrPhase(addr); }

static bool findBootloader(uint16_t *pid) {                  // probe with Get ID frames, not empty writes: the first frame the bootloader sees must be a command
  for (int tries = 0; tries < 30; tries++) {
    for (uint8_t a : { (uint8_t)0x56, (uint8_t)0x57, (uint8_t)0x51 }) {
      blAddr = a;
      if (blGetId(pid)) return true;
    }
    delay(100);
  }
  return false;
}

static bool doUpdateI2C() {
  uint32_t t0 = millis();
  out.printf("Update through J1 (I2C) to firmware v%s, %lu bytes\n", FW_VERSION, (unsigned long)FW_LEN);
  uint8_t id = 0, ma = 0, mi = 0;
  if (kbReg(0x00, &id) && id == 0x4B) {
    kbReg(0x01, &ma); kbReg(0x02, &mi);
    out.printf("1) Keyboard found, protocol v%u.%u. Sending the jump to the ROM bootloader...\n", ma, mi);
    Wire.beginTransmission(KB_ADDR); Wire.write(0x20); Wire.write(0xB0); Wire.write(0xA5);
    Wire.endTransmission();
    delay(300);
  } else {
    out.println("1) No keyboard at 0x5E, looking for the ROM bootloader...");
  }
  uint16_t pid = 0;
  if (!findBootloader(&pid)) {
    out.println("   The ROM bootloader did not answer (0x56/0x57/0x51). Nothing was erased: power-cycle the keyboard");
    out.println("   and the old firmware starts again. Check J1 (GND, 3V3, SDA, SCL).");
    return false;
  }
  out.printf("2) Bootloader at 0x%02X, chip ID 0x%03X %s\n", blAddr, pid, pid == 0x466 ? "(STM32G030/031/041: OK)" : "(unexpected!)");
  if (pid != 0x466) { out.println("   Stopping, nothing was erased."); return false; }
  out.println("3) Erasing the firmware pages (the user keymap is kept)...");
  bool restoreKm = false;
  if (!blEraseFirmware(&restoreKm)) { out.println("   Erase failed. After a power cycle the chip starts in the bootloader again: repeat 'u'."); return false; }
  // The first chunk holds the vector table. It is written last, after the rest is written and verified:
  // until then the first flash word stays erased, so after a power cut the STM32G0 empty check starts
  // the ROM bootloader again and 'u' can simply be repeated.
  static uint8_t page[BL_CHUNK], rb[BL_CHUNK];
  const uint32_t chunks = (FW_LEN + BL_CHUNK - 1) / BL_CHUNK;
  auto writeChunk = [&](uint32_t off) -> bool {
    size_t n = FW_LEN - off < BL_CHUNK ? FW_LEN - off : BL_CHUNK;
    memset(page, 0xFF, sizeof page); memcpy(page, FW_BIN + off, n);
    size_t n8 = (n + 7) & ~(size_t)7;
    if (blWrite(0x08000000 + off, page, n8)) return true;
    out.printf("\n   Write at 0x%08lX failed. Repeat 'u' (the chip stays in the bootloader).\n", (unsigned long)(0x08000000 + off));
    return false;
  };
  auto verifyChunk = [&](uint32_t off) -> bool {
    size_t n = FW_LEN - off < BL_CHUNK ? FW_LEN - off : BL_CHUNK;
    if (!blRead(0x08000000 + off, rb, n)) { out.printf("   Read at 0x%08lX failed\n", (unsigned long)(0x08000000 + off)); return false; }
    if (memcmp(rb, FW_BIN + off, n) == 0) return true;
    for (size_t i = 0; i < n; i++) if (rb[i] != FW_BIN[off + i]) {
      out.printf("   MISMATCH at 0x%08lX: %02X instead of %02X\n", (unsigned long)(0x08000000 + off + i), rb[i], FW_BIN[off + i]); break; }
    return false;
  };
  out.print("4) Writing");
  for (uint32_t c = 1; c < chunks; c++) {
    if (!writeChunk(c * BL_CHUNK)) return false;
    if (c % 8 == 7) out.print('.');
  }
  out.println();
  out.println("5) Verifying...");
  for (uint32_t c = 1; c < chunks; c++) if (!verifyChunk(c * BL_CHUNK)) return false;
  if (restoreKm) {
    out.println("   writing the keymap page back");
    static uint8_t kb[BL_CHUNK];
    for (uint32_t off = 0; off < TGT_PAGE_SIZE; off += BL_CHUNK) {
      if (!blWrite(TGT_KM_ADDR + off, kmPage + off, BL_CHUNK) || !blRead(TGT_KM_ADDR + off, kb, BL_CHUNK) ||
          memcmp(kb, kmPage + off, BL_CHUNK) != 0) {
        out.println("   the keymap page could not be written back: the keyboard will use the built-in layout");
        break;
      }
    }
  }
  out.println("   writing and verifying the vector table");
  if (!writeChunk(0) || !verifyChunk(0)) return false;
  out.println("   all bytes match");
  out.println("6) Starting the firmware (Go 0x08000000)...");
  blGo(0x08000000);
  delay(500);
  id = ma = mi = 0;
  bool ok = kbReg(0x00, &id) && id == 0x4B;
  if (ok) { kbReg(0x01, &ma); kbReg(0x02, &mi); }
  if (ok) out.printf("\n*** DONE: firmware v%s written over I2C in %.1f s, the keyboard answers (protocol v%u.%u) ***\nSend 'k' to check every key. Backlight: Fn + sun, tap for on/off, hold for brightness.\n\n",
                        FW_VERSION, (millis() - t0) / 1000.0, ma, mi);
  else out.println("\n*** Written and verified, but the keyboard did not answer after Go. Power-cycle it and send 's'. ***\n");
  return ok;
}

// ---------------------------------------------------------------- per-key check (every switch, with SW/D numbers)
static const char *const KNAME[60] = {                                  // EN / UA legends, as printed on the keys
  "`/ʼ", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "Backspace",
  "q/й", "w/ц", "e/у", "r/к", "t/е", "y/н", "u/г", "i/ш", "o/щ", "p/з", "[/х", "]/ї",
  "a/ф", "s/і", "d/в", "f/а", "g/п", "h/р", "j/о", "k/л", "l/д", ";/ж", "'/є", "Enter",
  "Shift", "z/я", "x/ч", "c/с", "v/м", "b/и", "n/т", "m/ь", ",/б", "./ю", "Up", "/",
  "Fn", "Ctrl", "Alt", "Lang", nullptr, "Space", nullptr, nullptr, nullptr, "Left", "Down", "Right" };
static int swOf(int pos) { if (pos < 52) return pos + 1; if (pos == 53) return 53; if (pos >= 57) return pos - 3; return 0; }
static const int MOD_POS[4] = {36, 49, 50, 48};                          // mods bit 0..3: Shift, Ctrl, Alt, Fn

static bool kbWrite(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(KB_ADDR); Wire.write(reg); Wire.write(v); return Wire.endTransmission() == 0;
}

static void doKeyCheck() {
  uint8_t id = 0;
  if (!kbReg(0x00, &id) || id != 0x4B) { out.println("The keyboard does not answer at I2C 0x5E."); return; }
  kbWrite(0x05, 0x0B);                                                  // INT_EN | RELEASES | SLEEP, no auto-repeat
  bool tested[60] = {false}; uint16_t presses[60] = {0}, bounces[60] = {0};
  uint32_t lastRelease[60] = {0}, pressedAt[60] = {0};
  int total = 0, need = 0;
  for (int i = 0; i < 60; i++) if (KNAME[i]) need++;
  out.printf("Key check. Press every key ONCE, briefly.\n");
  out.printf("Hold Shift, Ctrl, Alt and Fn together with any letter. Space: press both of its switches (SW53 and SW57).\n");
  out.printf("Send anything to see the summary.\n\n");
  while (!Serial.available()) {
    if (digitalRead(PIN_INT) == HIGH) { delay(1); continue; }
    uint8_t n = 0;
    if (!kbReg(0x04, &n) || n == 0) { delay(1); continue; }
    if (n > 16) n = 16;
    Wire.beginTransmission(KB_ADDR); Wire.write(0x10); Wire.endTransmission(false);
    if (Wire.requestFrom(KB_ADDR, (uint8_t)(n * 8)) != n * 8) continue;
    uint32_t now = millis();
    for (uint8_t i = 0; i < n; i++) {
      uint8_t ev[8];
      for (uint8_t &b : ev) b = Wire.read();
      int pos = ev[1];
      if (pos >= 60 || !KNAME[pos]) continue;
      for (int m = 0; m < 4; m++)
        if ((ev[2] & (1 << m)) && !tested[MOD_POS[m]]) {
          tested[MOD_POS[m]] = true; total++;
          out.printf("  ✔ %-9s SW%-2d D%-2d (modifier)             [%d/%d]\n", KNAME[MOD_POS[m]], swOf(MOD_POS[m]), swOf(MOD_POS[m]), total, need);
        }
      if (ev[0] == 1) {
        presses[pos]++;
        bool bounce = lastRelease[pos] && now - lastRelease[pos] < 80;
        if (bounce) bounces[pos]++;
        pressedAt[pos] = now;
        if (!tested[pos]) { tested[pos] = true; total++; }
        char mods[24] = "";
        if (ev[2] & 1) strcat(mods, "+Shift");
        if (ev[2] & 2) strcat(mods, "+Ctrl");
        if (ev[2] & 4) strcat(mods, "+Alt");
        if (ev[2] & 8) strcat(mods, "+Fn");
        out.printf("  %s %-9s SW%-2d D%-2d %-12s №%u  [%d/%d]%s\n", presses[pos] == 1 ? "✔" : "·", KNAME[pos], swOf(pos),
                      swOf(pos), mods, presses[pos], total, need, bounce ? "   <<< DOUBLE PRESS (bounce)" : "");
      } else if (ev[0] == 2) {
        lastRelease[pos] = now;
        if (pressedAt[pos] && now - pressedAt[pos] < 15) { bounces[pos]++; out.printf("      %s: pulse too short (%lu ms), looks like bounce\n", KNAME[pos], (unsigned long)(now - pressedAt[pos])); }
      }
    }
  }
  while (Serial.available()) Serial.read();
  kbWrite(0x05, 0x0D);                                                  // back to defaults
  out.printf("\n===== SUMMARY: %d of %d positions checked =====\n", total, need);
  int miss = 0;
  for (int i = 0; i < 60; i++) if (KNAME[i] && !tested[i]) {
    if (!miss++) out.println("Not pressed or not working:");
    if (i == 53) out.println("  Space     SW53 / SW57, diode D53");
    else out.printf("  %-9s SW%-2d D%-2d\n", KNAME[i], swOf(i), swOf(i));
  }
  if (!miss) out.println("All keys work.");
  int bad = 0;
  for (int i = 0; i < 60; i++) if (bounces[i]) {
    if (!bad++) out.println("Possible bounce (double presses):");
    out.printf("  %-9s SW%-2d D%-2d: %u time(s)\n", KNAME[i], swOf(i), swOf(i), bounces[i]);
  }
  if (!bad) out.println("No double presses detected.");
  out.println();
}

// ---------------------------------------------------------------- keyboard layout over I2C (protocol 1.2)
static const int KM_ENTRIES = 360, KM_CHUNK = 30;                        // 30 actions = 120 bytes per transfer
static const uint8_t REG_KEYMAP = 0x0B, REG_KM_LAYER = 0x30;
static const uint8_t KM_CUSTOM = 0x01, KM_BUSY = 0x02, KM_ERROR = 0x04;
static const uint32_t KA_CAPS = 0x10000000;

static bool kmEditable(int pos) {                                       // Shift, Fn, Ctrl, Alt, language key and empty positions are fixed
  return pos != 36 && pos != 48 && pos != 49 && pos != 50 && pos != 51 && pos != 52 && (pos < 54 || pos > 56);
}

static bool kbProtocol(uint8_t *ma, uint8_t *mi) {
  uint8_t id = 0;
  return kbReg(0x00, &id) && id == 0x4B && kbReg(0x01, ma) && kbReg(0x02, mi);
}

static bool kbHasKeymap() {
  uint8_t ma = 0, mi = 0;
  return kbProtocol(&ma, &mi) && (ma > 1 || (ma == 1 && mi >= 2));
}

static bool kmCommand(uint8_t cmd, bool confirm) {
  Wire.beginTransmission(KB_ADDR); Wire.write(0x20); Wire.write(cmd);
  if (confirm) Wire.write(0xA5);
  return Wire.endTransmission() == 0;
}

// The keyboard carries out key map commands in its main loop and reports BUSY meanwhile. A flash erase stalls it
// for up to ~40 ms, longer than the ESP32-S3 accepts clock stretching, so wait before asking.
static bool kmWaitIdle(uint8_t *st, uint32_t firstWaitMs) {
  delay(firstWaitMs);
  for (uint32_t t0 = millis(); millis() - t0 < 3000; delay(20))
    if (kbReg(REG_KEYMAP, st) && !(*st & KM_BUSY)) return true;
  return false;
}

static bool kmRead(uint32_t *km) {
  for (int i = 0; i < KM_ENTRIES; i += KM_CHUNK) {
    Wire.beginTransmission(KB_ADDR); Wire.write(REG_KM_LAYER); Wire.write(i / 60); Wire.write(i % 60);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(KB_ADDR, (uint8_t)(KM_CHUNK * 4)) != KM_CHUNK * 4) return false;
    for (int j = 0; j < KM_CHUNK; j++) {
      uint32_t v = 0;
      for (int b = 0; b < 4; b++) v |= (uint32_t)Wire.read() << (8 * b);
      km[i + j] = v;
    }
  }
  return true;
}

// Writes the whole layout, saves it and reads it back. msg receives the reason on failure.
static bool kmWrite(const uint32_t *km, String &msg) {
  if (!kbHasKeymap()) { msg = "the keyboard does not answer, or its firmware is older than 1.2"; return false; }
  uint8_t st = 0;
  if (!kmCommand(0x4B, false) || !kmWaitIdle(&st, 10)) { msg = "I2C error"; return false; }   // edit buffer = active layout
  for (int i = 0; i < KM_ENTRIES; i += KM_CHUNK) {
    Wire.beginTransmission(KB_ADDR); Wire.write(REG_KM_LAYER); Wire.write(i / 60); Wire.write(i % 60);
    for (int j = 0; j < KM_CHUNK; j++)
      for (int b = 0; b < 4; b++) Wire.write((uint8_t)(km[i + j] >> (8 * b)));
    if (Wire.endTransmission() != 0) { msg = "I2C error while sending the layout"; return false; }
  }
  if (!kmCommand(0x53, true) || !kmWaitIdle(&st, 80)) { msg = "the keyboard did not finish saving"; return false; }
  if (st & KM_ERROR) { msg = "the keyboard refused the layout (a key holds something it cannot type)"; return false; }
  static uint32_t back[KM_ENTRIES];
  if (!kmRead(back)) { msg = "saved, but reading it back failed"; return false; }
  for (int i = 0; i < KM_ENTRIES; i++) {
    const int layer = i / 60, pos = i % 60;
    if (!kmEditable(pos)) continue;
    const uint32_t want = (layer & 1) ? (km[i] & ~KA_CAPS) : km[i];   // shifted layers carry no Caps flag
    if (back[i] != want) { msg = "saved, but the read-back differs at layer " + String(layer) + " key " + String(pos); return false; }
  }
  return true;
}

static bool kmDefault(String &msg) {
  if (!kbHasKeymap()) { msg = "the keyboard does not answer, or its firmware is older than 1.2"; return false; }
  uint8_t st = 0;
  if (!kmCommand(0x44, true) || !kmWaitIdle(&st, 80)) { msg = "the keyboard did not finish"; return false; }
  if (st & (KM_ERROR | KM_CUSTOM)) { msg = "erasing the layout failed"; return false; }
  return true;
}

// ---------------------------------------------------------------- web page (Wi-Fi access point)
static WebServer server(80);
static String apName;

static String jsonEscape(const String &s) {
  String o; o.reserve(s.length() + 16);
  for (size_t i = 0; i < s.length(); i++) {
    const char c = s[i];
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if (c == '\n') o += "\\n";
    else if ((uint8_t)c < 0x20) { if (c != '\r') o += ' '; }
    else o += c;
  }
  return o;
}

static void reply(bool ok, const String &msg) {
  server.send(ok ? 200 : 500, "application/json", String("{\"ok\":") + (ok ? "true" : "false") + ",\"msg\":\"" + jsonEscape(msg) + "\"}");
}

static void webStatus() {
  uint8_t ma = 0, mi = 0, st = 0;
  const bool found = kbProtocol(&ma, &mi);
  const bool keymap = found && (ma > 1 || (ma == 1 && mi >= 2));
  if (keymap) kbReg(REG_KEYMAP, &st);
  String j = String("{\"found\":") + (found ? "true" : "false") + ",\"proto\":\"" + ma + "." + mi + "\",\"keymap\":" +
             (keymap ? "true" : "false") + ",\"custom\":" + ((st & KM_CUSTOM) ? "true" : "false") + ",\"fw\":\"" FW_VERSION "\"}";
  server.send(200, "application/json", j);
}

static void webGetKeymap() {
  static uint32_t km[KM_ENTRIES];
  if (!kbHasKeymap()) return reply(false, "the keyboard does not answer, or its firmware is older than 1.2");
  if (!kmRead(km)) return reply(false, "I2C error while reading the layout");
  String j; j.reserve(KM_ENTRIES * 11 + 24);
  j = "{\"ok\":true,\"km\":[";
  for (int i = 0; i < KM_ENTRIES; i++) { if (i) j += ','; j += String(km[i]); }
  j += "]}";
  server.send(200, "application/json", j);
}

static void webPostKeymap() {
  static uint32_t km[KM_ENTRIES];
  const String body = server.arg("plain");
  int n = 0; size_t p = 0;
  while (n < KM_ENTRIES && p < body.length()) {
    char *end = nullptr;
    const unsigned long v = strtoul(body.c_str() + p, &end, 10);
    if (end == body.c_str() + p) break;
    km[n++] = (uint32_t)v;
    p = end - body.c_str();
    if (p < body.length() && body[p] == ',') p++;
  }
  if (n != KM_ENTRIES || p != body.length()) return reply(false, "expected 360 numbers");
  String msg;
  const bool ok = kmWrite(km, msg);
  out.printf("Web: save layout: %s %s\n", ok ? "OK" : "FAILED", msg.c_str());
  reply(ok, msg);
}

static void webDefault() {
  String msg;
  const bool ok = kmDefault(msg);
  out.printf("Web: factory layout: %s %s\n", ok ? "OK" : "FAILED", msg.c_str());
  reply(ok, msg);
}

// Key test: start switches on release events and off auto-repeat, stop restores the defaults;
// every call returns the events waiting in the keyboard (one 8-byte event per transfer).
static void webEvents() {
  if (server.hasArg("stop")) { kbWrite(0x05, 0x0D); return reply(true, ""); }
  uint8_t id = 0;
  if (!kbReg(0x00, &id) || id != 0x4B) return reply(false, "the keyboard does not answer");
  if (server.hasArg("start")) kbWrite(0x05, 0x0B);                     // INT_EN | RELEASES | SLEEP
  uint8_t n = 0;
  String j = "{\"ok\":true,\"ev\":[";
  if (kbReg(0x04, &n) && n) {
    if (n > 16) n = 16;
    for (uint8_t i = 0; i < n; i++) {
      Wire.beginTransmission(KB_ADDR); Wire.write(0x10);
      if (Wire.endTransmission(false) != 0 || Wire.requestFrom(KB_ADDR, (uint8_t)8) != 8) break;
      if (i) j += ',';
      j += '[';
      for (int b = 0; b < 8; b++) { if (b) j += ','; j += String(Wire.read()); }
      j += ']';
    }
  }
  j += "]}";
  server.send(200, "application/json", j);
}

static void webUpdate() {
  out.buf = ""; out.capture = true;
  const bool ok = doUpdateI2C();
  out.capture = false;
  server.send(200, "application/json", String("{\"ok\":") + (ok ? "true" : "false") + ",\"log\":\"" + jsonEscape(out.buf) + "\"}");
  out.buf = "";
}

static void webBegin() {
  uint8_t mac[6];
  WiFi.mode(WIFI_AP);
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);                               // softAPmacAddress() reads zeros before the AP starts
  char name[24];
  snprintf(name, sizeof name, "BFU-KB56-%02X%02X", mac[4], mac[5]);
  apName = name;
  WiFi.softAP(name, WIFI_PASSWORD);
  // Low transmit power: enough for a phone on the same desk, and much smaller current pulses on the 3V3 rail
  // that also feeds the keyboard (at full power its backlight flickers with every Wi-Fi burst).
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  server.on("/", HTTP_GET, [] { server.send(200, "text/html; charset=utf-8", WEB_UI); });
  server.on("/api/status", HTTP_GET, webStatus);
  server.on("/api/keymap", HTTP_GET, webGetKeymap);
  server.on("/api/keymap", HTTP_POST, webPostKeymap);
  server.on("/api/default", HTTP_POST, webDefault);
  server.on("/api/update", HTTP_POST, webUpdate);
  server.on("/api/events", HTTP_ANY, webEvents);
  server.onNotFound([] { server.sendHeader("Location", "/"); server.send(302, "text/plain", ""); });
  server.begin();
}

// ---------------------------------------------------------------- UI
static void menu() {
  out.printf("\n=== BFU-KB56 flasher (ESP32-S3): firmware v%s, %lu bytes, CRC32 %08lX ===\n",
                FW_VERSION, (unsigned long)FW_LEN, (unsigned long)FW_CRC32);
  out.println("  u  update through J1 (I2C, no SWD needed)");
  out.println("  f  program over SWD (pads J2: erase, write, verify, run)");
  out.println("  i  identify the chip over SWD");
  out.println("  k  check every key (SW/D numbers, modifiers, bounce)");
  out.println("  t  type test over I2C");
  out.println("  s  scan the I2C bus");
  out.printf("Web page: connect to Wi-Fi \"%s\" (password %s), open http://%s\n",
             apName.c_str(), WIFI_PASSWORD, WiFi.softAPIP().toString().c_str());
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  gpio_reset_pin(PIN_SWCLK); gpio_reset_pin(PIN_SWDIO); gpio_reset_pin(PIN_NRST);
  gpio_set_direction(PIN_SWCLK, GPIO_MODE_OUTPUT); gpio_set_level(PIN_SWCLK, 1);
  gpio_set_pull_mode(PIN_SWDIO, GPIO_PULLUP_ONLY); dioIn();
  gpio_set_level(PIN_NRST, 1); gpio_set_direction(PIN_NRST, GPIO_MODE_INPUT_OUTPUT_OD);
  gpio_set_pull_mode(PIN_NRST, GPIO_PULLUP_ONLY);
  pinMode(PIN_INT, INPUT_PULLUP);
  Wire.begin(PIN_SDA, PIN_SCL, 100000);
  webBegin();
  menu();
}

void loop() {
  server.handleClient();
  if (!Serial.available()) return;
  char c = Serial.read();
  if (c == 'i' || c == 'I') { out.println(); doIdentify(); menu(); }
  else if (c == 'f' || c == 'F') { out.println(); doFlash(); menu(); }
  else if (c == 'k' || c == 'K') { out.println(); while (Serial.available()) Serial.read(); delay(300); doKeyCheck(); menu(); }
  else if (c == 's' || c == 'S') { out.println(); doScan(); menu(); }
  else if (c == 'u' || c == 'U') { out.println(); doUpdateI2C(); menu(); }
  else if (c == 't' || c == 'T') { out.println(); while (Serial.available()) Serial.read(); delay(300); doTest(); menu(); }
}
