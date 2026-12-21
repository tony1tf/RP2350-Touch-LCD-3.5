// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Pin assignments, panel initialisation values and touch controller registers in
// this file come from Waveshare's example package for this board, which is
// licensed under the Apache License 2.0.  See NOTICE.
//
// ST7796 panel driver for the Waveshare RP2350-Touch-LCD-3.5-C.
// Register values for the panel initialisation were taken from Waveshare's example
// package (LCD_3in5_init), and the pin numbers from its DEV_Config.h.
#include "display.h"
#include "font_aa.h"
#include <SPI.h>

static uint8_t swapbuf[480 * 2];

static inline void cs_low(void)  { digitalWrite(LCD_CS_PIN, LOW); }
static inline void cs_high(void) { digitalWrite(LCD_CS_PIN, HIGH); }
static inline void dc_cmd(void)  { digitalWrite(LCD_DC_PIN, LOW); }
static inline void dc_data(void) { digitalWrite(LCD_DC_PIN, HIGH); }

static void wr_cmd(uint8_t c)
{
    dc_cmd();
    cs_low();
    SPI.transfer(c);
    cs_high();
}

static void wr_data(uint8_t d)
{
    dc_data();
    cs_low();
    SPI.transfer(d);
    cs_high();
}

// Opens a drawing window and leaves chip select low, ready for a pixel burst.
static void set_window(int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > LCD_W - 1) x1 = LCD_W - 1;
    if (y1 > LCD_H - 1) y1 = LCD_H - 1;
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;

    dc_cmd();
    cs_low();
    SPI.transfer(0x2A);
    dc_data();
    SPI.transfer(x0 >> 8); SPI.transfer(x0 & 0xFF);
    SPI.transfer(x1 >> 8); SPI.transfer(x1 & 0xFF);

    dc_cmd();
    SPI.transfer(0x2B);
    dc_data();
    SPI.transfer(y0 >> 8); SPI.transfer(y0 & 0xFF);
    SPI.transfer(y1 >> 8); SPI.transfer(y1 & 0xFF);

    dc_cmd();
    SPI.transfer(0x2C);  // memory write; chip select stays low
    dc_data();
}

// Sends native RGB565 pixels, swapping the byte order the panel expects.
static void write_pixels(const uint16_t *p, int n)
{
    int i = 0;
    while (i < n) {
        int chunk = n - i;
        if (chunk > (int)(sizeof(swapbuf) / 2)) chunk = sizeof(swapbuf) / 2;
        for (int k = 0; k < chunk; ++k) {
            uint16_t v = p[i + k];
            swapbuf[2 * k]     = (uint8_t)(v >> 8);
            swapbuf[2 * k + 1] = (uint8_t)(v & 0xFF);
        }
        SPI.transfer(swapbuf, chunk * 2);
        i += chunk;
    }
}

static void write_pixel(uint16_t v)
{
    uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)(v & 0xFF) };
    SPI.transfer(b, 2);
}

void lcd_init(void)
{
    pinMode(LCD_CS_PIN, OUTPUT);
    pinMode(LCD_DC_PIN, OUTPUT);
    pinMode(LCD_RST_PIN, OUTPUT);
    pinMode(LCD_BL_PIN, OUTPUT);
    digitalWrite(LCD_CS_PIN, HIGH);
    digitalWrite(LCD_DC_PIN, HIGH);
    digitalWrite(LCD_RST_PIN, HIGH);

    SPI.setRX(LCD_MISO_PIN);
    SPI.setCS(LCD_CS_PIN);
    SPI.setSCK(LCD_CLK_PIN);
    SPI.setTX(LCD_MOSI_PIN);
    SPI.begin();
    // Set the bus format and speed before the first transfer: without a
    // beginTransaction the peripheral would still be on its default settings.
    SPI.beginTransaction(SPISettings(20000000, MSBFIRST, SPI_MODE0));

    digitalWrite(LCD_RST_PIN, HIGH); delay(100);
    digitalWrite(LCD_RST_PIN, LOW);  delay(100);
    digitalWrite(LCD_RST_PIN, HIGH); delay(100);

    wr_cmd(0x11);                     // sleep out
    delay(120);
    wr_cmd(0x36); wr_data(0x28);      // MADCTL: landscape (MV + BGR)

    wr_cmd(0x3A); wr_data(0x05);      // 16 bits per pixel
    wr_cmd(0xF0); wr_data(0xC3);
    wr_cmd(0xF0); wr_data(0x96);
    wr_cmd(0xB4); wr_data(0x01);
    wr_cmd(0xB7); wr_data(0xC6);
    wr_cmd(0xC0); wr_data(0x80); wr_data(0x45);
    wr_cmd(0xC1); wr_data(0x13);
    wr_cmd(0xC2); wr_data(0xA7);
    wr_cmd(0xC5); wr_data(0x0A);
    wr_cmd(0xE8); wr_data(0x40); wr_data(0x8A); wr_data(0x00); wr_data(0x00);
                  wr_data(0x29); wr_data(0x19); wr_data(0xA5); wr_data(0x33);
    wr_cmd(0xE0); wr_data(0xD0); wr_data(0x08); wr_data(0x0F); wr_data(0x06);
                  wr_data(0x06); wr_data(0x33); wr_data(0x30); wr_data(0x33);
                  wr_data(0x47); wr_data(0x17); wr_data(0x13); wr_data(0x13);
                  wr_data(0x2B); wr_data(0x31);
    wr_cmd(0xE1); wr_data(0xD0); wr_data(0x0A); wr_data(0x11); wr_data(0x0B);
                  wr_data(0x09); wr_data(0x07); wr_data(0x2F); wr_data(0x33);
                  wr_data(0x47); wr_data(0x38); wr_data(0x15); wr_data(0x16);
                  wr_data(0x2C); wr_data(0x32);
    wr_cmd(0xF0); wr_data(0x3C);
    wr_cmd(0xF0); wr_data(0x69);
    delay(120);
    wr_cmd(0x21);                     // inversion on, as in Waveshare's example
    wr_cmd(0x29);                     // display on
    SPI.beginTransaction(SPISettings(LCD_SPI_HZ, MSBFIRST, SPI_MODE0));
    lcd_backlight(100);
}

void lcd_backlight(uint8_t percent)
{
    if (percent > 100) percent = 100;
    analogWrite(LCD_BL_PIN, (int)(percent * 2.55f));
}


void lcd_fill(uint16_t colour)
{
    lcd_fill_rect(0, 0, LCD_W, LCD_H, colour);
}

void lcd_fill_rect(int x, int y, int w, int h, uint16_t colour)
{
    if (w <= 0 || h <= 0) return;
    set_window(x, y, x + w - 1, y + h - 1);
    for (int i = 0; i < w; ++i) {
        swapbuf[2 * i]     = (uint8_t)(colour >> 8);
        swapbuf[2 * i + 1] = (uint8_t)(colour & 0xFF);
    }
    for (int r = 0; r < h; ++r) SPI.transfer(swapbuf, w * 2);
    cs_high();
}

void lcd_image(int x, int y, int w, int h, const uint16_t *pixels)
{
    if (w <= 0 || h <= 0) return;
    set_window(x, y, x + w - 1, y + h - 1);
    write_pixels(pixels, w * h);
    cs_high();
}

void lcd_pixel(int x, int y, uint16_t colour)
{
    if (x < 0 || y < 0 || x >= LCD_W || y >= LCD_H) return;
    set_window(x, y, x, y);
    write_pixel(colour);
    cs_high();
}

void lcd_hline(int x, int y, int w, uint16_t colour)
{
    if (w <= 0 || y < 0 || y >= LCD_H) return;
    set_window(x, y, x + w - 1, y);
    for (int i = 0; i < w; ++i) write_pixel(colour);
    cs_high();
}

void lcd_vline(int x, int y, int h, uint16_t colour)
{
    if (h <= 0 || x < 0 || x >= LCD_W) return;
    set_window(x, y, x, y + h - 1);
    for (int i = 0; i < h; ++i) write_pixel(colour);
    cs_high();
}

void lcd_rect(int x, int y, int w, int h, uint16_t colour)
{
    lcd_hline(x, y, w, colour);
    lcd_hline(x, y + h - 1, w, colour);
    lcd_vline(x, y, h, colour);
    lcd_vline(x + w - 1, y, h, colour);
}

int lcd_text_width(const char *s)
{
    return lcd_char_w() * (int)strlen(s);
}

int lcd_char_w(void) { return FONT_CELL_W + 1; }   // one pixel gap between glyphs
int lcd_line_h(void) { return FONT_CELL_H; }

static uint16_t textbuf[(FONT_CELL_W + 1) * FONT_CELL_H];

// Blends one glyph pixel between the background and foreground colours using the
// coverage value from the font: 0 = background only, 255 = full foreground.
static inline uint16_t blend565(uint16_t fg, uint16_t bg, uint8_t a)
{
    if (a == 255) return fg;
    if (a == 0) return bg;
    const uint16_t fr = (fg >> 11) & 0x1F, fg_g = (fg >> 5) & 0x3F, fb = fg & 0x1F;
    const uint16_t br = (bg >> 11) & 0x1F, bg_g = (bg >> 5) & 0x3F, bb = bg & 0x1F;
    const uint16_t r = (uint16_t)((fr * a + br * (255 - a)) / 255);
    const uint16_t g = (uint16_t)((fg_g * a + bg_g * (255 - a)) / 255);
    const uint16_t b = (uint16_t)((fb * a + bb * (255 - a)) / 255);
    return (uint16_t)((r << 11) | (g << 5) | b);
}

// Draws text with the anti-aliased font.  Each character is written as its own
// window: the glyph, plus one extra column of background colour on the right.
// Painting that gap column matters when the background is not black, otherwise
// the unpainted strip between characters shows through as a thin dark line.
int lcd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg)
{
    const int start = x;
    const int cellw = FONT_CELL_W + 1;      // glyph plus its gap column
    const int cellh = FONT_CELL_H;

    for (; *s; ++s) {
        int c = (unsigned char)*s;
        if (c < FONT_FIRST || c > FONT_LAST) c = ' ';
        if (x + cellw > LCD_W || y + cellh > LCD_H) break;

        const uint8_t *ink = FONT_AA[c - FONT_FIRST];
        for (int r = 0; r < cellh; ++r) {
            const uint8_t *src = &ink[r * FONT_CELL_W];
            uint16_t *dst = &textbuf[r * cellw];
            for (int col = 0; col < FONT_CELL_W; ++col) {
                dst[col] = blend565(fg, bg, src[col]);
            }
            dst[FONT_CELL_W] = bg;          // the gap column
        }
        lcd_image(x, y, cellw, cellh, textbuf);
        x += cellw;
    }
    return x - start;
}
