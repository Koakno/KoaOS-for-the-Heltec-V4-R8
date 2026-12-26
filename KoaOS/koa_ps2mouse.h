/*
 * koa_ps2mouse.h -- a PS/2 mouse on two GPIOs (adapted from Os2V4's ps2mouse.h).
 * PS/2 is a 5 V bus and the ESP32-S3 is NOT 5 V tolerant: power the mouse from 3.3 V (tested with one mouse)
 * or use a two-channel level shifter.
 */
#ifndef KOA_PS2MOUSE_H
#define KOA_PS2MOUSE_H
#include <Arduino.h>

#ifndef KOA_MOUSE_CLK
#define KOA_MOUSE_CLK  3
#endif
#ifndef KOA_MOUSE_DATA
#define KOA_MOUSE_DATA 16     // also the RCA video pin on the V4-R8: no mouse while RCA runs
#endif

static volatile uint16_t ps2Buf[64];             // byte, plus PS2_FIRST if it came after a pause (= starts a packet)
#define PS2_FIRST 0x100
static volatile uint32_t ps2Good = 0;             // when the last good byte arrived
static volatile bool ps2Bad = false;              // a byte was damaged: ignore everything up to the next pause
static volatile uint8_t ps2Head = 0, ps2Tail = 0, ps2Bit = 0, ps2Byte = 0, ps2Par = 0;
static volatile uint32_t ps2Last = 0;

static void IRAM_ATTR ps2Isr() {                  // start, 8 data (LSB first), odd parity, stop; sampled on falling clock
  uint32_t now = micros();
  if (now - ps2Last > 2000) ps2Bit = 0;           // a long gap means a new frame
  ps2Last = now;
  int d = digitalRead(KOA_MOUSE_DATA);
  if (ps2Bit == 0) {
    if (!d) { ps2Bit = 1; ps2Byte = 0; ps2Par = 0; }
    return;
  }
  if (ps2Bit <= 8) { if (d) { ps2Byte |= 1 << (ps2Bit - 1); ps2Par ^= 1; } }
  else if (ps2Bit == 9) ps2Par ^= d;
  else {
    ps2Bit = 0;
    if (!d || !ps2Par) { ps2Bad = true; return; }
    uint16_t v = ps2Byte;
    if (now - ps2Good > 4000) { v |= PS2_FIRST; ps2Bad = false; }   // bytes of one packet are about 1 ms apart
    ps2Good = now;
    uint8_t n = (ps2Head + 1) & 63;
    if (!ps2Bad && n != ps2Tail) { ps2Buf[ps2Head] = v; ps2Head = n; } else ps2Bad = true;
    return;
  }
  ps2Bit++;
}

struct Ps2Mouse {
  bool present = false;
  uint8_t pkt[3]; int n = 0;

  static bool waitClk(int level) {
    uint32_t t = micros();
    while (digitalRead(KOA_MOUSE_CLK) != level) if (micros() - t > 15000) return false;
    return true;
  }
  bool send(uint8_t v) {                           // host -> mouse
    detachInterrupt(digitalPinToInterrupt(KOA_MOUSE_CLK));
    digitalWrite(KOA_MOUSE_CLK, LOW); delayMicroseconds(120);
    digitalWrite(KOA_MOUSE_DATA, LOW); digitalWrite(KOA_MOUSE_CLK, HIGH); delayMicroseconds(5);
    uint16_t frame = v | ((__builtin_parity(v) ? 0 : 1) << 8) | (1 << 9);
    bool ok = true;
    for (int i = 0; i < 10 && ok; i++) {
      ok = waitClk(LOW);
      digitalWrite(KOA_MOUSE_DATA, (frame >> i) & 1);
      ok = ok && waitClk(HIGH);
    }
    digitalWrite(KOA_MOUSE_DATA, HIGH);
    ok = ok && waitClk(LOW) && waitClk(HIGH);      // ack
    ps2Bit = 0;
    attachInterrupt(digitalPinToInterrupt(KOA_MOUSE_CLK), ps2Isr, FALLING);
    delayMicroseconds(10); ps2Bit = 0; ps2Bad = false;   // forget any stale edge that fired on re-attach
    return ok;
  }
  int recv(uint32_t ms) {
    uint32_t t = millis();
    while (ps2Head == ps2Tail) { if (millis() - t > ms) return -1; delay(1); }
    uint8_t v = ps2Buf[ps2Tail] & 0xFF; ps2Tail = (ps2Tail + 1) & 63; return v;
  }
  bool begin() {
    ps2Head = ps2Tail = ps2Bit = 0; ps2Bad = false; n = 0;
    digitalWrite(KOA_MOUSE_CLK, HIGH); digitalWrite(KOA_MOUSE_DATA, HIGH);
    pinMode(KOA_MOUSE_CLK, OUTPUT_OPEN_DRAIN | PULLUP); pinMode(KOA_MOUSE_DATA, OUTPUT_OPEN_DRAIN | PULLUP);
    attachInterrupt(digitalPinToInterrupt(KOA_MOUSE_CLK), ps2Isr, FALLING);
    if (!send(0xFF) || recv(100) != 0xFA || recv(1000) != 0xAA) return present = false;
    recv(100);                                     // device id
    return present = send(0xF4) && recv(100) == 0xFA;
  }
  void end() {
    detachInterrupt(digitalPinToInterrupt(KOA_MOUSE_CLK));
    pinMode(KOA_MOUSE_CLK, INPUT); pinMode(KOA_MOUSE_DATA, INPUT);
    present = false;
  }
  // one complete packet per call: dy positive = down the screen; btn bit0 = left
  bool poll(int* dx, int* dy, int* btn) {
    while (ps2Head != ps2Tail) {
      uint16_t raw = ps2Buf[ps2Tail]; ps2Tail = (ps2Tail + 1) & 63;
      uint8_t v = raw & 0xFF;
      if (raw & PS2_FIRST) n = 0;                  // a packet with a byte missing is thrown away here
      else if (n == 0) continue;                   // and never read from the middle
      if (n == 1 && pkt[0] == 0xAA && v == 0x00) { n = 0; present = send(0xF4); continue; }   // hot-plugged
      if (n == 0 && !(v & 0x08) && v != 0xAA) continue;
      pkt[n++] = v;
      if (n < 3) continue;
      n = 0;
      present = true;
      if (pkt[0] & 0xC0) continue;                 // overflow bits: not a believable movement
      *dx = pkt[1] - ((pkt[0] & 0x10) ? 256 : 0);
      *dy = -(pkt[2] - ((pkt[0] & 0x20) ? 256 : 0));
      *btn = pkt[0] & 7;
      return true;
    }
    return false;
  }
};
#endif
