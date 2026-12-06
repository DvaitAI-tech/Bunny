// nixxa: the XPT2046 resistive touch controller that sits on ST7789 TFT
// modules. It shares the panel's SPI bus (SCK, MOSI) and adds MISO, its own
// chip select and the pen interrupt line. See docs/ARCHITECTURE.md, "Touch".
#pragma once

#include <stdint.h>

struct NxTouchPins {
  int8_t cs, irq;
};

// Call after nxDisplayBegin, and only when the ST7789 is the panel (SPI is
// running with MISO then). The controller cannot be probed: with nothing
// wired the pulled-up IRQ line just never reports a touch.
void nxTouchBegin(const NxTouchPins *pins);
bool nxTouchEnabled();
// Poll from the loop task, as often as possible. Returns true once per tap:
// when the pen has been down for 20 ms, and not again until it has been up
// for 50 ms. rawX / rawY get the 12-bit ADC readings (0..4095, uncalibrated,
// in the panel's portrait axes).
bool nxTouchTap(uint32_t nowMs, uint16_t *rawX, uint16_t *rawY);
