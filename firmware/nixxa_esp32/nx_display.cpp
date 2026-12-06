// nixxa: SSD1306 over I2C, ST7789 over SPI, and framebuffer drawing. See
// nx_display.h.
#include "nx_display.h"

#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <string.h>

#include "nx_font5x7.h"
#include "qrcodegen.h"

static uint8_t panelKind;
static uint8_t addr;
static uint32_t clockHz;
static size_t wireChunk = 32; // payload bytes per transfer after the control byte

// ---------------------------------------------------------------------------
// Panel
// ---------------------------------------------------------------------------
static bool probe(uint8_t a)
{
  Wire.beginTransmission(a);
  return Wire.endTransmission() == 0;
}

static void command(uint8_t c)
{
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)0x00); // control byte: commands follow
  Wire.write(c);
  Wire.endTransmission();
}

// ---------------------------------------------------------------------------
// ST7789 240x320 over SPI (write-only). Landscape, 320x240; the 128x64
// framebuffer is drawn at 2x (256x128) in the centre, lit pixels white.
// ---------------------------------------------------------------------------
static const uint32_t TFT_HZ = 20000000;
static const uint16_t TFT_X0 = (320 - 256) / 2;
static const uint16_t TFT_Y0 = (240 - 128) / 2;
static NxTftPins tp;
static bool tftAll;             // repaint every row on the next push
static uint8_t tftShadow[1024]; // what the panel shows now
static uint8_t tftLine[512];    // one output row: 256 px, RGB565 big-endian
static uint16_t tintTop = 0xFFFF, tintBottom = 0xFFFF;
static uint16_t tftRowColor[64]; // lit colour of each framebuffer row

static void tftRowColors()
{
  for (int y = 0; y < 64; y++) {
    int r = ((tintTop >> 11) * (63 - y) + (tintBottom >> 11) * y) / 63;
    int g = (((tintTop >> 5) & 63) * (63 - y) + ((tintBottom >> 5) & 63) * y) / 63;
    int b = ((tintTop & 31) * (63 - y) + (tintBottom & 31) * y) / 63;
    tftRowColor[y] = (uint16_t)((r << 11) | (g << 5) | b);
  }
}

static void tftCommand(uint8_t c, const uint8_t *data = nullptr, size_t n = 0)
{
  digitalWrite(tp.cs, LOW);
  digitalWrite(tp.dc, LOW);
  SPI.write(c);
  if (n) {
    digitalWrite(tp.dc, HIGH);
    SPI.writeBytes(data, n);
  }
  digitalWrite(tp.cs, HIGH);
}

// Sets the window and leaves the panel selected, waiting for pixel data.
static void tftWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  const uint8_t xs[4] = { (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 };
  const uint8_t ys[4] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
  tftCommand(0x2A, xs, 4);
  tftCommand(0x2B, ys, 4);
  digitalWrite(tp.cs, LOW);
  digitalWrite(tp.dc, LOW);
  SPI.write(0x2C);
  digitalWrite(tp.dc, HIGH);
}

static void tftBegin(const NxTftPins *pins)
{
  tp = *pins;
  pinMode(tp.cs, OUTPUT);
  pinMode(tp.dc, OUTPUT);
  pinMode(tp.rst, OUTPUT);
  digitalWrite(tp.cs, HIGH);
  digitalWrite(tp.rst, HIGH);
  delay(10);
  digitalWrite(tp.rst, LOW);
  delay(100);
  digitalWrite(tp.rst, HIGH);
  delay(150);
  SPI.begin(tp.sck, tp.miso, tp.mosi, -1);

  SPI.beginTransaction(SPISettings(TFT_HZ, MSBFIRST, SPI_MODE0));
  tftCommand(0x01); // software reset
  delay(150);
  tftCommand(0x11); // sleep out
  delay(120);
  const uint8_t rgb565 = 0x55, landscape = 0x60;
  tftCommand(0x3A, &rgb565, 1);
  tftCommand(0x36, &landscape, 1);
  tftCommand(0x21); // inversion on: this is "normal" on these IPS panels
  // Black everywhere before the panel is switched on.
  memset(tftLine, 0, sizeof(tftLine));
  tftWindow(0, 0, 319, 239);
  for (int i = 0; i < 320 * 240 * 2 / (int)sizeof(tftLine); i++) SPI.writeBytes(tftLine, sizeof(tftLine));
  digitalWrite(tp.cs, HIGH);
  tftCommand(0x29); // display on
  SPI.endTransaction();

  memset(tftShadow, 0, sizeof(tftShadow));
  tftRowColors();
  tftAll = true;
  panelKind = NX_PANEL_ST7789;
  clockHz = TFT_HZ;
}

static bool tftRowDirty(const uint8_t *fb, int y)
{
  if (tftAll) return true;
  const uint8_t *a = fb + (y >> 3) * 128, *b = tftShadow + (y >> 3) * 128;
  uint8_t m = (uint8_t)(1u << (y & 7));
  for (int x = 0; x < 128; x++)
    if ((a[x] ^ b[x]) & m) return true;
  return false;
}

// Only the rows that changed since the last push are sent.
static void tftPush(const uint8_t *fb)
{
  SPI.beginTransaction(SPISettings(TFT_HZ, MSBFIRST, SPI_MODE0));
  for (int y = 0; y < 64;) {
    if (!tftRowDirty(fb, y)) {
      y++;
      continue;
    }
    int y1 = y;
    while (y1 + 1 < 64 && tftRowDirty(fb, y1 + 1)) y1++;
    tftWindow(TFT_X0, (uint16_t)(TFT_Y0 + 2 * y), (uint16_t)(TFT_X0 + 255), (uint16_t)(TFT_Y0 + 2 * y1 + 1));
    for (int r = y; r <= y1; r++) {
      const uint8_t *p = fb + (r >> 3) * 128;
      uint8_t m = (uint8_t)(1u << (r & 7));
      const uint8_t hi = (uint8_t)(tftRowColor[r] >> 8), lo = (uint8_t)tftRowColor[r];
      for (int x = 0; x < 128; x++) {
        uint8_t *q = tftLine + 4 * x;
        bool lit = p[x] & m;
        q[0] = q[2] = lit ? hi : 0;
        q[1] = q[3] = lit ? lo : 0;
      }
      SPI.writeBytes(tftLine, sizeof(tftLine));
      SPI.writeBytes(tftLine, sizeof(tftLine));
    }
    digitalWrite(tp.cs, HIGH);
    y = y1 + 1;
  }
  SPI.endTransaction();
  memcpy(tftShadow, fb, sizeof(tftShadow));
  tftAll = false;
}

static void tftConfig(bool invert, bool rotate180)
{
  const uint8_t madctl = rotate180 ? 0xA0 : 0x60;
  SPI.beginTransaction(SPISettings(TFT_HZ, MSBFIRST, SPI_MODE0));
  tftCommand(0x36, &madctl, 1);
  tftCommand(invert ? 0x20 : 0x21);
  SPI.endTransaction();
  tftAll = true; // the face area is centred, so a repaint covers the old image
}

// ---------------------------------------------------------------------------
uint8_t nxDisplayBegin(int sda, int scl, const NxTftPins *tft)
{
  panelKind = NX_PANEL_NONE;
  // A whole page (control byte + 128 data bytes) in one transfer when the
  // driver accepts a larger buffer; otherwise split it.
  if (Wire.setBufferSize(256) >= 129) wireChunk = 128;
  addr = 0;
  if (Wire.begin(sda, scl, 400000)) {
    Wire.setTimeOut(20); // ms: a missing or stuck panel can't hang the loop
    static const uint8_t addrs[2] = { 0x3C, 0x3D };
    for (uint8_t i = 0; i < 2 && !addr; i++)
      if (probe(addrs[i])) addr = addrs[i];
    if (!addr) Wire.end();
  }
  if (!addr) {
    if (tft) tftBegin(tft);
    return 0;
  }
  panelKind = NX_PANEL_SSD1306;
  clockHz = 400000;
  // Many modules run fine at 1 MHz; keep it only if the panel still ACKs.
  if (Wire.setClock(1000000) && probe(addr)) clockHz = 1000000;
  else Wire.setClock(400000);

  // Init sequence from the original working sketch (same as the AVR firmware).
  static const uint8_t init[] = { 0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14, 0x20, 0x02,
                                  0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6, 0xAF };
  for (size_t i = 0; i < sizeof(init); i++) command(init[i]);
  return addr;
}

uint8_t nxDisplayKind() { return panelKind; }
uint8_t nxDisplayAddr() { return addr; }
uint32_t nxDisplayClock() { return clockHz; }

void nxDisplayConfig(uint8_t contrast, bool invert, bool rotate180)
{
  if (panelKind == NX_PANEL_ST7789) {
    tftConfig(invert, rotate180);
    return;
  }
  if (!addr) return;
  command(0x81);
  command(contrast);
  command(rotate180 ? 0xA0 : 0xA1);
  command(rotate180 ? 0xC0 : 0xC8);
  command(invert ? 0xA7 : 0xA6);
}

void nxDisplayTint(uint16_t top, uint16_t bottom)
{
  if (top == tintTop && bottom == tintBottom) return;
  tintTop = top;
  tintBottom = bottom;
  tftRowColors();
  tftAll = true;
}

void nxDisplayPush(const uint8_t *fb)
{
  if (panelKind == NX_PANEL_ST7789) {
    tftPush(fb);
    return;
  }
  if (!addr) return;
  for (uint8_t page = 0; page < 8; page++) {
    Wire.beginTransmission(addr);
    Wire.write((uint8_t)0x00);
    Wire.write((uint8_t)(0xB0 + page));
    Wire.write((uint8_t)0x00); // column 0, low nibble
    Wire.write((uint8_t)0x10); // column 0, high nibble
    Wire.endTransmission();
    const uint8_t *p = fb + page * 128;
    for (size_t off = 0; off < 128; off += wireChunk) {
      size_t n = 128 - off < wireChunk ? 128 - off : wireChunk;
      Wire.beginTransmission(addr);
      Wire.write((uint8_t)0x40); // control byte: data follows
      Wire.write(p + off, n);
      Wire.endTransmission();
    }
  }
}

// ---------------------------------------------------------------------------
// Framebuffer
// ---------------------------------------------------------------------------
void nxFbClear(uint8_t *fb) { memset(fb, 0, 1024); }

void nxFbSet(uint8_t *fb, int x, int y, bool on)
{
  if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
  uint8_t m = (uint8_t)(1u << (y & 7));
  if (on) fb[(y >> 3) * 128 + x] |= m;
  else fb[(y >> 3) * 128 + x] &= (uint8_t)~m;
}

void nxFbFill(uint8_t *fb, int x, int y, int w, int h, bool on)
{
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) nxFbSet(fb, i, j, on);
}

void nxFbHLine(uint8_t *fb, int x0, int x1, int y)
{
  for (int x = x0; x <= x1; x++) nxFbSet(fb, x, y, true);
}

int nxTextWidth(size_t n) { return n ? (int)n * 6 - 1 : 0; }

static void glyph(uint8_t *fb, int x, int y, char c, int sy, int clipTop, int clipBot, bool on, bool big)
{
  static const uint8_t kBigW[5] = { 2, 1, 2, 1, 2 };
  if ((uint8_t)c < NX_FONT_FIRST || (uint8_t)c > NX_FONT_LAST) c = '?';
  const uint8_t *g = NX_FONT5X7 + ((uint8_t)c - NX_FONT_FIRST) * 5;
  for (int col = 0; col < 5; col++) {
    uint8_t bits = g[col];
    int w = big ? kBigW[col] : 1;
    for (int row = 0; row < 7; row++) {
      if (!(bits & (1u << row))) continue;
      for (int dy = 0; dy < sy; dy++) {
        int py = y + row * sy + dy;
        if (py < clipTop || py >= clipBot) continue;
        for (int dx = 0; dx < w; dx++) nxFbSet(fb, x + dx, py, on);
      }
    }
    x += w;
  }
}

int nxText(uint8_t *fb, int x, int y, const char *s, size_t n, int clipTop, int clipBot, bool on)
{
  if (y + 7 <= clipTop || y >= clipBot) return x + (int)n * 6;
  for (size_t i = 0; i < n && s[i]; i++, x += 6) glyph(fb, x, y, s[i], 1, clipTop, clipBot, on, false);
  return x;
}

// big: double height, columns 2,1,2,1,2 px wide (9 px per glyph), as on AVR.
void nxTextCentered(uint8_t *fb, int y, const char *s, bool big)
{
  int adv = big ? 9 : 6;
  int len = (int)strlen(s);
  int x = (128 - (len * adv - 1)) / 2;
  for (; *s; s++, x += adv) glyph(fb, x, y, *s, big ? 2 : 1, 0, 64, true, big);
}

void nxIcon16(uint8_t *fb, int x, int y, const uint8_t icon[32])
{
  for (int r = 0; r < 16; r++)
    for (int c = 0; c < 16; c++)
      if (icon[r * 2 + (c >> 3)] & (0x80u >> (c & 7))) nxFbSet(fb, x + c, y + r, true);
}

void nxIcon32(uint8_t *fb, int x, int y, const uint8_t icon[128])
{
  for (int r = 0; r < 32; r++)
    for (int c = 0; c < 32; c++)
      if (icon[r * 4 + (c >> 3)] & (0x80u >> (c & 7))) nxFbSet(fb, x + c, y + r, true);
}

const uint8_t NX_ICON_BELL[32] = {
  0x01, 0x80, 0x03, 0xC0, 0x07, 0xE0, 0x0F, 0xF0, 0x0F, 0xF0, 0x1F, 0xF8, 0x1F, 0xF8, 0x1F, 0xF8,
  0x1F, 0xF8, 0x3F, 0xFC, 0x7F, 0xFE, 0xFF, 0xFF, 0x00, 0x00, 0x03, 0xC0, 0x01, 0x80, 0x00, 0x00
};

const uint8_t NX_ICON_PHONE[32] = {
  0x60, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0xF0, 0x00, 0x70, 0x00, 0x38, 0x00, 0x1C, 0x00, 0x0E, 0x00,
  0x07, 0x00, 0x03, 0x80, 0x01, 0xC6, 0x00, 0xEF, 0x00, 0x7F, 0x00, 0x3F, 0x00, 0x1E, 0x00, 0x00
};

// ---------------------------------------------------------------------------
// QR
// ---------------------------------------------------------------------------
static uint8_t qr[qrcodegen_BUFFER_LEN_FOR_VERSION(3)];
static bool qrOk;

bool nxQrSet(const char *text)
{
  uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(3)];
  qrOk = false;
  if (!qrcodegen_isAlphanumeric(text) ||
      qrcodegen_calcSegmentBufferSize(qrcodegen_Mode_ALPHANUMERIC, strlen(text)) > sizeof(tmp))
    return false;
  struct qrcodegen_Segment seg = qrcodegen_makeAlphanumeric(text, tmp);
  // boostEcl off: the contract fixes ECC M (boosting would pick Q at version 3).
  qrOk = qrcodegen_encodeSegmentsAdvanced(&seg, 1, qrcodegen_Ecc_MEDIUM, 1, 3, qrcodegen_Mask_AUTO, false, tmp, qr);
  return qrOk;
}

int nxQrSize() { return qrOk ? qrcodegen_getSize(qr) : 0; }

void nxQrDraw(uint8_t *fb)
{
  if (!qrOk) return;
  int n = qrcodegen_getSize(qr);
  int px = n * 2;
  int x0 = (64 - px) / 2, y0 = (64 - px) / 2; // 29 modules: a 3 px quiet zone
  nxFbFill(fb, 0, 0, 64, 64, true);           // light background
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (qrcodegen_getModule(qr, x, y)) nxFbFill(fb, x0 + 2 * x, y0 + 2 * y, 2, 2, false);
}
