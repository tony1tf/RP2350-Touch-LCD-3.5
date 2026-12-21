// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Pin assignments, panel initialisation values and touch controller registers in
// this file come from Waveshare's example package for this board, which is
// licensed under the Apache License 2.0.  See NOTICE.
//
// ST7796 320x480 IPS panel driver for the Waveshare RP2350-Touch-LCD-3.5-C.
// Pins and the panel initialisation sequence come from Waveshare's example package
// (examples/Arduino/01_GUI: DEV_Config.h and LCD_3in5.cpp), Apache-2.0.
#ifndef DISPLAY_H
#define DISPLAY_H

#include <Arduino.h>

// Panel orientation used by this sketch: landscape, 480 x 320.
#define LCD_W 480
#define LCD_H 320

// Pins (Waveshare DEV_Config.h)
#define LCD_RST_PIN   23
#define LCD_DC_PIN    20
#define LCD_BL_PIN    22
#define LCD_CS_PIN    21
#define LCD_CLK_PIN   18
#define LCD_MOSI_PIN  19
#define LCD_MISO_PIN   4
#define LCD_SPI_HZ    60000000UL

// Colours are native RGB565; the driver byte-swaps on the wire.
#define COL_BLACK   0x0000
#define COL_WHITE   0xFFFF
#define COL_GREY    0x8410
#define COL_DGREY   0x39E7
#define COL_DIM     0x4208
#define COL_GREEN   0x07E0
#define COL_DGREEN  0x0320
#define COL_RED     0xF800
#define COL_YELLOW  0xFFE0
#define COL_CYAN    0x07FF
#define COL_ORANGE  0xFD20
#define COL_BLUE    0x001F
#define COL_NAVY    0x000F
#define COL_BTN     0x39E7
#define COL_BTN_ON  0x04FF

void lcd_init(void);
void lcd_backlight(uint8_t percent);

void lcd_fill(uint16_t colour);
void lcd_fill_rect(int x, int y, int w, int h, uint16_t colour);
void lcd_rect(int x, int y, int w, int h, uint16_t colour);
void lcd_pixel(int x, int y, uint16_t colour);
void lcd_hline(int x, int y, int w, uint16_t colour);
void lcd_vline(int x, int y, int h, uint16_t colour);
void lcd_image(int x, int y, int w, int h, const uint16_t *pixels);

// Anti-aliased text, one character cell per glyph.  Returns the text width in pixels.
int lcd_text(int x, int y, const char *s, uint16_t fg, uint16_t bg);
int lcd_text_width(const char *s);

int lcd_char_w(void);           // width of one character cell, including its gap
int lcd_line_h(void);           // height of one text line

#endif
