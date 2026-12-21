// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Calibration output: a 10 kHz square wave on GPIO0, for checking the scope and for
// an external trigger source (jumper it to a logic input).
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
#ifndef CAL_H
#define CAL_H

#include <Arduino.h>

#define CAL_PIN 0
#define CAL_HZ  10000

void cal_begin(void);     // starts the square wave on CAL_PIN

#endif
