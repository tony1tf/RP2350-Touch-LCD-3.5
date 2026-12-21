// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
//  Oscilloscope for the Waveshare RP2350-Touch-LCD-3.5(-C)
//  RP2350B, 3.5 inch 320x480 IPS (ST7796 over SPI), FT6336 capacitive touch.
//
//  Signal input: GP41 (A1), an ADC pin of the RP2350B (ADC channels are GPIO40..47).
//  0 to 3.3 V single ended, with no attenuator and no protection on this input.
//
//  The rest of the sketch is in the other files of this folder:
//    scope.h, scope_state.cpp   shared settings and smaller helpers
//    scope_sample.cpp           ADC capture, trigger search, measurements
//    scope_draw.cpp             graticule, waveform and status drawing
//    scope_ui.cpp               touch buttons, actions, calibration
//    display.cpp/.h             ST7796 panel driver
//    touch.cpp/.h               FT6336 touch driver
//    capture.cpp/.h             ADC, logic inputs, DMA
//    scope_store.cpp            settings and calibration in flash
//    cal.cpp/.h                 10 kHz calibration output on GPIO0
//
//  Start-up shows a red test screen first, so a black screen can be told apart
//  from a fault later on.  Settings and the touch calibration are kept in flash;
//  the first run calibrates the touch screen.

#include <Arduino.h>

#include "cal.h"
#include "scope.h"

void setup(void)
{
    // A watchdog turns any hang into a clean restart rather than a dead screen that
    // needs a manual reset.
    rp2040.wdt_begin(4000);

    // 1. Backlight first, with a plain GPIO and no SPI at all.  If the panel is
    //    powered, the screen should glow during this test even before the
    //    controller has been initialised.
    pinMode(LCD_BL_PIN, OUTPUT);
    digitalWrite(LCD_BL_PIN, HIGH);
    delay(500);
    digitalWrite(LCD_BL_PIN, LOW);

    // 2. Panel.
    lcd_init();
    lcd_fill(COL_RED);
    delay(500);
    lcd_fill(COL_BLACK);

    scope_defaults();          // defaults in RAM before anything is drawn

    // 3. Touch controller.
    touch_begin();

    // 4. ADC and DMA.
    capture_begin();

    // Calibration output: 10 kHz square wave on GPIO0, for checking the scope or
    // for an external trigger (jumper it to a logic input).
    cal_begin();

    // 5. Saved settings and calibration.  Flash is only touched now that the
    //    display is known to be working, so a failure here cannot leave a
    //    blank screen with no explanation.
    layout_buttons();
    lcd_fill(COL_BLACK);
    if (!load_settings()) {
        lcd_text(2, 2, "First use: calibrate the touch screen", COL_WHITE, COL_BLACK);
        lcd_text(2, 2 + TEXT_H + 4, "Touch both crosses with a finger", COL_GREY, COL_BLACK);
        delay(2000);
        calibrate_touch();
        save_settings_now();
    }

    lcd_fill(COL_BLACK);
    show_buttons();
    show_status();
    invalidate_plot();
}

// How many sweeps without a trigger AUTO mode tries before it free-runs.
static const int AUTO_MISS_HUNT = 200;
static int auto_misses = 0;

void loop(void)
{
    rp2040.wdt_reset();      // the display loop is alive

    handle_touch();
    status_tick();

    if (running && !acquiring) start_acquisition();

    if (acquiring && capture_done()) {
        acquiring = false;

        // If no trigger edge was found in this sweep, do not show it untriggered:
        // start another sweep straight away and keep hunting, the way a scope does.
        // In AUTO mode give up after a short while and show the sweep anyway, so a
        // missing or too-slow signal still appears.
        if (!trigger_sweep()) {
            if (settings.mode == MODE_AUTO && ++auto_misses >= AUTO_MISS_HUNT) {
                auto_misses = 0;            // free-run this one
            } else {
                return;                     // try again on the next pass
            }
        } else {
            auto_misses = 0;
        }

        have_data = true;
        process_capture();
        show_status();
        if (settings.mode == MODE_SINGLE) running = false;
    }

    // Write settings to flash a couple of seconds after the last change.
    if (settings_dirty && (millis() - settings_changed_ms) > 2000) {
        settings_dirty = false;
        save_settings_now();
    }
}
