// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Pin assignments, panel initialisation values and touch controller registers in
// this file come from Waveshare's example package for this board, which is
// licensed under the Apache License 2.0.  See NOTICE.
//
// FT6336 capacitive touch driver for the Waveshare RP2350-Touch-LCD-3.5-C.
// Register addresses and the I2C address come from Waveshare's example package
// (FT6336U.h/.cpp, Apache-2.0); the coordinate mapping here is written fresh so the
// panel rotation can be calibrated on the board.
#ifndef TOUCH_H
#define TOUCH_H

#include <Arduino.h>

#define TOUCH_SDA_PIN  34
#define TOUCH_SCL_PIN  35
#define TOUCH_RST_PIN  24
#define TOUCH_INT_PIN  25
#define TOUCH_I2C_ADDR 0x38

struct touch_cal_t {
    uint8_t xsrc;   // 0: raw X feeds display X, 1: raw Y feeds display X
    uint8_t ysrc;   // likewise for display Y
    float ax, bx;   // display X = ax * raw(axis xsrc) + bx
    float ay, by;   // display Y = ay * raw(axis ysrc) + by
};

void touch_begin(void);
void touch_defaults(void);              // sensible guess for landscape use
touch_cal_t touch_get_cal(void);
void touch_set_cal(const touch_cal_t &cal);

// Raw panel coordinates straight from the controller (0..319 and 0..479).
bool touch_read_raw(int &rx, int &ry);

// True while a finger is down; returns calibrated display coordinates.
bool touch_read(int &x, int &y);

#endif
