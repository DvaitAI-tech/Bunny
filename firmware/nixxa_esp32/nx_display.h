// nixxa: the 128x64 panel plus the framebuffer drawing used for the QR screen,
// notification cards and the call screen. The face itself is drawn by the
// DeskBunny engine. Framebuffer: SSD1306 page layout, 1 = lit.
// Panels: SSD1306 over I2C (Wire), or an ST7789 240x320 TFT over SPI that
// shows the same framebuffer at 2x in landscape (see docs/ARCHITECTURE.md).
#pragma once

#include <stddef.h>
#include <stdint.h>

enum { NX_PANEL_NONE = 0, NX_PANEL_SSD1306 = 1, NX_PANEL_ST7789 = 2 };

// ST7789 wiring. Hardware SPI on sck/mosi. The panel itself is write-only;
// miso is the touch controller's data out on the same bus (nx_touch.h), -1
// when there is none.
struct NxTftPins {
  int8_t sck, mosi, cs, dc, rst, miso;
};

// Probe 0x3C then 0x3D at 400 kHz, try 1 MHz, send the AVR init sequence.
// Returns the address found. With no I2C panel and `tft` given, the ST7789 is
// initialised instead (it cannot be probed, so it is assumed present) and 0 is
// returned. With neither, drawing calls are no-ops.
uint8_t nxDisplayBegin(int sda, int scl, const NxTftPins *tft = nullptr);
uint8_t nxDisplayKind(); // NX_PANEL_*
uint8_t nxDisplayAddr();
uint32_t nxDisplayClock(); // bus clock in Hz (I2C or SPI)
void nxDisplayPush(const uint8_t *fb);
// Contrast, invert (0xA7) and rotate180 (0xA0/0xC0) are done by the panel.
// ST7789: invert and rotate180 only (no backlight pin, contrast is ignored).
void nxDisplayConfig(uint8_t contrast, bool invert, bool rotate180);
// Colour of lit pixels on the ST7789: RGB565, blended from `top` (row 0) to
// `bottom` (row 63). Takes effect on the next push. No-op on the SSD1306.
#define NX_RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
void nxDisplayTint(uint16_t top, uint16_t bottom);

void nxFbClear(uint8_t *fb);
void nxFbSet(uint8_t *fb, int x, int y, bool on);
void nxFbFill(uint8_t *fb, int x, int y, int w, int h, bool on);
void nxFbHLine(uint8_t *fb, int x0, int x1, int y);

// 5x7 text, 6 px per character. Pixels outside rows [clipTop, clipBot) are
// skipped. Characters outside 0x20..0x7E are drawn as '?'. Returns the end x.
int nxText(uint8_t *fb, int x, int y, const char *s, size_t n, int clipTop = 0, int clipBot = 64, bool on = true);
int nxTextWidth(size_t n);
void nxTextCentered(uint8_t *fb, int y, const char *s, bool big = false);
// 16x16, 1 bpp, row-major, MSB first, 1 = lit (the NOTIFY icon format).
void nxIcon16(uint8_t *fb, int x, int y, const uint8_t icon[32]);
// 32x32, 1 bpp, row-major, MSB first, 1 = lit (the app logo sent on NOTIFY).
void nxIcon32(uint8_t *fb, int x, int y, const uint8_t icon[128]);
extern const uint8_t NX_ICON_BELL[32];
extern const uint8_t NX_ICON_PHONE[32];

// QR for text (alphanumeric, ECC M, version <= 3). nxQrSet returns false if it
// doesn't fit; nxQrDraw draws it at 2 px per module, dark modules on a lit
// square at the left edge (x 0..63).
bool nxQrSet(const char *text);
void nxQrDraw(uint8_t *fb);
int nxQrSize();
