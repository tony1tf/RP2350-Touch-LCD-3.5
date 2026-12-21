// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
// Settings and touch calibration kept in flash.
//
// The EEPROM library emulates flash storage.  Nothing here is called during the
// early part of start-up: the display is brought up first, so a problem with
// flash access can never leave a blank screen with no explanation.
#include "scope.h"

#include <EEPROM.h>


// Set to 0 to keep settings in RAM only.  That is a quick way to tell whether a
// problem is connected with writing flash at all.
#ifndef SAVE_SETTINGS
#define SAVE_SETTINGS 1
#endif

#define STORE_MAGIC   0x53434F50u   // "SCOP"
#define STORE_VERSION 1

struct stored_t {
    uint32_t magic;
    uint8_t version;
    uint8_t tb_index;
    uint8_t vdiv_index;
    uint8_t mode;
    uint8_t ac;
    uint8_t rising;
    uint8_t disp;
    int16_t trig_y;
    int16_t pos_off;
    touch_cal_t cal;
    uint32_t checksum;
    // Added after the first release.  The checksum covers everything above, so
    // settings saved by the earlier version still validate; the new field is
    // range checked on load instead.
    uint8_t trig_ch;
    uint8_t reserved[3];
};

static bool begun = false;

static void begin_once(void)
{
    if (begun) return;
    EEPROM.begin(sizeof(stored_t) + 16);
    begun = true;
}

// Sum of the bytes before the checksum field.
static uint32_t checksum_of(const stored_t &st)
{
    const uint8_t *p = (const uint8_t *)&st;
    uint32_t sum = 0;
    const size_t n = offsetof(stored_t, checksum);
    for (size_t i = 0; i < n; ++i) sum = sum * 31u + p[i];
    return sum;
}

static bool plausible(const stored_t &st)
{
    if (st.tb_index >= TB_COUNT) return false;
    if (st.vdiv_index >= VDIV_COUNT) return false;
    if (st.mode > MODE_SINGLE) return false;
    if (st.disp > DISP_LOGIC) return false;
    if (st.trig_ch > TRIG_EXT) return false;
    if (st.trig_y < 1 || st.trig_y > PLOT_H - 2) return false;
    if (st.pos_off < -20000 || st.pos_off > 20000) return false;
    if (st.cal.xsrc > 1 || st.cal.ysrc > 1) return false;
    if (st.cal.xsrc == st.cal.ysrc) return false;
    if (!(st.cal.ax > -4.0f && st.cal.ax < 4.0f)) return false;
    if (!(st.cal.ay > -4.0f && st.cal.ay < 4.0f)) return false;
    if (st.cal.bx < -2000.0f || st.cal.bx > 2000.0f) return false;
    if (st.cal.by < -2000.0f || st.cal.by > 2000.0f) return false;
    return true;
}

bool load_settings(void)
{
    begin_once();

    stored_t st;
    EEPROM.get(0, st);
    if (st.magic != STORE_MAGIC) {
        return false;
    }
    if (st.version != STORE_VERSION) {
        return false;
    }
    if (st.checksum != checksum_of(st)) {
        return false;
    }
    if (!plausible(st)) {
        return false;
    }

    settings.tb_index = st.tb_index;
    settings.vdiv_index = st.vdiv_index;
    settings.mode = st.mode;
    settings.ac = st.ac;
    settings.rising = st.rising;
    settings.disp = st.disp;
    settings.trig_y = st.trig_y;
    settings.pos_off = st.pos_off;
    settings.cal = st.cal;
    settings.trig_ch = (st.trig_ch > TRIG_EXT) ? TRIG_CH1 : st.trig_ch;
    touch_set_cal(settings.cal);
    return true;
}

void save_settings_now(void)
{
#if !SAVE_SETTINGS
    return;
#else
    begin_once();

    // Stop the ADC and its DMA before touching flash.  The write stalls the bus for
    // tens of milliseconds, and a transfer in flight must not be left mid way.
    // The main loop starts a fresh capture once this returns.
    capture_abort();
    acquiring = false;


    stored_t st;
    memset(&st, 0, sizeof(st));
    st.magic = STORE_MAGIC;
    st.version = STORE_VERSION;
    st.tb_index = settings.tb_index;
    st.vdiv_index = settings.vdiv_index;
    st.mode = settings.mode;
    st.ac = settings.ac;
    st.rising = settings.rising;
    st.disp = settings.disp;
    st.trig_y = settings.trig_y;
    st.pos_off = settings.pos_off;
    st.cal = settings.cal;
    st.trig_ch = settings.trig_ch;
    st.checksum = checksum_of(st);

    EEPROM.put(0, st);
    EEPROM.commit();
#endif
}
