// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Pin assignments, panel initialisation values and touch controller registers in
// this file come from Waveshare's example package for this board, which is
// licensed under the Apache License 2.0.  See NOTICE.
//
#include "touch.h"
#include "display.h"
#include <Wire.h>

static touch_cal_t cal;

static const uint8_t REG_TD_STATUS = 0x02;   // number of touch points
static const uint8_t REG_TOUCH1_X  = 0x03;   // X high nibble, then X low byte
static const uint8_t REG_TOUCH1_Y  = 0x05;
static const uint8_t REG_CHIP_ID   = 0xA3;   // 0x64 on the FT6336
static const uint8_t REG_G_MODE    = 0xA4;

static bool read_regs(uint8_t reg, uint8_t *buf, size_t n)
{
    Wire1.beginTransmission(TOUCH_I2C_ADDR);
    Wire1.write(reg);
    if (Wire1.endTransmission(false) != 0) return false;
    if (Wire1.requestFrom((uint8_t)TOUCH_I2C_ADDR, (uint8_t)n) != (uint8_t)n) return false;
    for (size_t i = 0; i < n; ++i) buf[i] = (uint8_t)Wire1.read();
    return true;
}

static void write_reg(uint8_t reg, uint8_t value)
{
    Wire1.beginTransmission(TOUCH_I2C_ADDR);
    Wire1.write(reg);
    Wire1.write(value);
    Wire1.endTransmission();
}

void touch_defaults(void)
{
    // Landscape with MADCTL 0x28: the display X axis follows the controller's Y,
    // and the display Y axis follows the controller's X, both reversed.  This
    // matches what was measured on the board; if a build ever feels wrong, the
    // CAL button measures it properly and the result is saved to flash.
    cal.xsrc = 1;              // display X from raw Y
    cal.ysrc = 0;              // display Y from raw X
    cal.ax = -1.0f; cal.bx = 479.0f;
    cal.ay = -1.0f; cal.by = 319.0f;
}

touch_cal_t touch_get_cal(void) { return cal; }
void touch_set_cal(const touch_cal_t &c) { cal = c; }

void touch_begin(void)
{
    pinMode(TOUCH_RST_PIN, OUTPUT);
    pinMode(TOUCH_INT_PIN, INPUT_PULLUP);

    digitalWrite(TOUCH_RST_PIN, HIGH); delay(10);
    digitalWrite(TOUCH_RST_PIN, LOW);  delay(10);
    digitalWrite(TOUCH_RST_PIN, HIGH); delay(300);

    Wire1.setSDA(TOUCH_SDA_PIN);
    Wire1.setSCL(TOUCH_SCL_PIN);
    Wire1.setClock(400000);
    Wire1.begin();

    touch_defaults();

    write_reg(REG_G_MODE, 0x00);   // polling mode rather than interrupt-triggered
}

bool touch_read_raw(int &rx, int &ry)
{
    uint8_t points = 0;
    if (!read_regs(REG_TD_STATUS, &points, 1)) return false;
    if ((points & 0x0F) == 0) return false;

    uint8_t xy[4];
    if (!read_regs(REG_TOUCH1_X, xy, 4)) return false;
    rx = (((int)(xy[0] & 0x0F)) << 8) | xy[1];
    ry = (((int)(xy[2] & 0x0F)) << 8) | xy[3];
    return true;
}

bool touch_read(int &x, int &y)
{
    int rx = 0, ry = 0;
    if (!touch_read_raw(rx, ry)) return false;
    const float xr = cal.xsrc ? (float)ry : (float)rx;
    const float yr = cal.ysrc ? (float)ry : (float)rx;
    x = (int)(cal.ax * xr + cal.bx + 0.5f);
    y = (int)(cal.ay * yr + cal.by + 0.5f);
    return true;
}
