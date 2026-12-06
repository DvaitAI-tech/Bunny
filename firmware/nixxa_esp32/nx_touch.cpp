// nixxa: XPT2046 touch on the ST7789's SPI bus. See nx_touch.h.
#include "nx_touch.h"

#include <Arduino.h>
#include <SPI.h>

static const uint32_t TOUCH_HZ = 1000000; // the XPT2046 tops out near 2 MHz
static const uint32_t DOWN_MS = 20, UP_MS = 50;
// Control bytes: start, channel, 12-bit, differential, power-down between
// conversions (which also keeps the pen interrupt enabled).
static const uint8_t CMD_X = 0xD0, CMD_Y = 0x90;

static NxTouchPins tp;
static bool enabled;
static bool armed = true;  // the pen has been up since the last tap
static bool wasDown;
static uint32_t since;     // when the pen line last changed

void nxTouchBegin(const NxTouchPins *pins)
{
  tp = *pins;
  pinMode(tp.cs, OUTPUT);
  digitalWrite(tp.cs, HIGH);
  pinMode(tp.irq, INPUT_PULLUP);
  // One conversion with power-down bits 00, so the pen interrupt is on.
  SPI.beginTransaction(SPISettings(TOUCH_HZ, MSBFIRST, SPI_MODE0));
  digitalWrite(tp.cs, LOW);
  SPI.transfer(CMD_X);
  SPI.transfer16(0);
  digitalWrite(tp.cs, HIGH);
  SPI.endTransaction();
  wasDown = false;
  armed = true;
  since = millis();
  enabled = true;
}

bool nxTouchEnabled() { return enabled; }

// The first conversion after a channel switch is noisy: each channel is read
// twice and the second value kept. The next command rides in the low byte of
// each 16-bit transfer.
static void readRaw(uint16_t *x, uint16_t *y)
{
  SPI.beginTransaction(SPISettings(TOUCH_HZ, MSBFIRST, SPI_MODE0));
  digitalWrite(tp.cs, LOW);
  SPI.transfer(CMD_X);
  SPI.transfer16(CMD_X);
  *x = (uint16_t)((SPI.transfer16(CMD_Y) >> 3) & 0x0FFF);
  SPI.transfer16(CMD_Y);
  *y = (uint16_t)((SPI.transfer16(0) >> 3) & 0x0FFF);
  digitalWrite(tp.cs, HIGH);
  SPI.endTransaction();
}

bool nxTouchTap(uint32_t nowMs, uint16_t *rawX, uint16_t *rawY)
{
  if (!enabled) return false;
  bool down = digitalRead(tp.irq) == LOW;
  if (down != wasDown) {
    wasDown = down;
    since = nowMs;
    return false;
  }
  uint32_t held = (uint32_t)(nowMs - since);
  if (!down) {
    if (held >= UP_MS) armed = true;
    return false;
  }
  if (!armed || held < DOWN_MS) return false;
  armed = false;
  readRaw(rawX, rawY);
  // Reading drives the pen line; restart the timing from its settled state.
  wasDown = digitalRead(tp.irq) == LOW;
  since = nowMs;
  return true;
}
