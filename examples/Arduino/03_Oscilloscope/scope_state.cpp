// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
// State and small helpers.
//
// Settings live in RAM only: the earlier version wrote them to flash at start-up,
// which is the one thing that could hang before the display was up.  Nothing here
// touches flash, so start-up is just the panel, the touch controller and the ADC.
#include "scope.h"

const timebase_t TB[] = {
    { 500000,  480 },   //  96 us per division
    { 500000,  960 },   // 192 us
    { 500000, 1920 },   // 384 us
    { 500000, 3072 },   // 614 us
    { 250000, 3072 },   // 1.2 ms
    { 125000, 3072 },   // 2.5 ms
    {  62500, 3072 },   // 4.9 ms
    {  31250, 3072 },   // 9.8 ms
    {  15625, 3072 },   // 20 ms
    {   7812, 3072 },   // 39 ms
    {   3906, 3072 },   // 79 ms
    {   1953, 3072 },   // 157 ms
    {    976, 3072 },   // 315 ms
    {    488, 3072 },   // 629 ms
};
// Time bases used when only the digital inputs are captured: the trigger is a logic
// input and the display is LOGIC, so the ADC is not needed at all and the PIO can run
// up to 20 MS/s (40 times the fastest analogue rate).  Same layout as TB above, so the
// T- / T+ buttons keep working; the same position simply means a faster time base.
const timebase_t TB_FAST[] = {
    { 20000000,  480 },   //  2.4 us per division
    { 20000000,  960 },   //  4.8 us
    { 20000000, 1920 },   //  9.6 us
    { 20000000, 3072 },   // 15.4 us
    { 10000000, 3072 },   // 30.7 us
    {  5000000, 3072 },   // 61.4 us
    {  2000000, 3072 },   // 154 us
    {  1000000, 3072 },   // 307 us
    {   500000, 3072 },   // 614 us
    {   250000, 3072 },   // 1.2 ms
    {   125000, 3072 },   // 2.5 ms
    {    62500, 3072 },   // 4.9 ms
    {    31250, 3072 },   // 9.8 ms
    {    15625, 3072 },   // 20 ms
};
const int TB_COUNT = sizeof(TB) / sizeof(TB[0]);
static_assert(sizeof(TB_FAST) / sizeof(TB_FAST[0]) == sizeof(TB) / sizeof(TB[0]),
              "the two time base tables must have the same length");

const float VPERDIV[] = { 0.05f, 0.1f, 0.2f, 0.5f, 1.0f, 2.0f };
const int VDIV_COUNT = sizeof(VPERDIV) / sizeof(VPERDIV[0]);

settings_t settings;

bool running = true;
bool acquiring = false;
bool have_data = false;
uint32_t cap_w = 3072;
uint32_t cap_n = 4096;
uint32_t disp_start = 0;

bool stat_trig = false;
float stat_vmin, stat_vmax, stat_vpp, stat_vmean, stat_freq, stat_duty;
float stat_vpp2 = 0.0f;

bool settings_dirty = false;
uint32_t settings_changed_ms = 0;

float shown_seconds(void)
{
    const uint32_t fs = capture_actual_rate();
    return fs ? (float)cap_w / (float)fs : 0.0f;
}

float sec_per_div(void)
{
    return shown_seconds() / (float)DIV_X;
}

float counts_per_div(void)
{
    return VPERDIV[settings.vdiv_index] * COUNTS_PER_VOLT;
}

float px_per_count(void)
{
    return (float)PXDIV_Y / counts_per_div();
}

// Value that maps to the middle of the plot: ADC mid scale, or zero when AC
// coupling has taken the average out.
float display_zero(void)
{
    return settings.ac ? (float)settings.pos_off : (float)(2048 + settings.pos_off);
}

// One press of POS+ or POS- moves the trace by one division, so the movement is
// obvious whatever the vertical scale is.  (It used to move 64 counts, which is
// about one pixel at 1 V per division.)
int pos_step(void)
{
    const int step = (int)counts_per_div();
    return (step > 0) ? step : 1;
}

// Keeps the trace position inside a range that cannot overflow or look silly.
void clamp_pos(void)
{
    if (settings.pos_off > 20000) settings.pos_off = 20000;
    if (settings.pos_off < -20000) settings.pos_off = -20000;
}

void mark_settings_changed(void)
{
    settings_dirty = true;
    settings_changed_ms = millis();
}

void fmt_time(float sec, char *out)
{
    if (sec < 1e-6f)      snprintf(out, 16, "%.0fns", sec * 1e9f);
    else if (sec < 1e-3f) snprintf(out, 16, "%.0fus", sec * 1e6f);
    else if (sec < 1.0f)  snprintf(out, 16, "%.2fms", sec * 1e3f);
    else                  snprintf(out, 16, "%.2fs", sec);
}

void fmt_volt(float v, char *out)
{
    if (v < 0.0f) v = 0.0f;
    if (v < 1.0f) snprintf(out, 16, "%dmV", (int)(v * 1000.0f + 0.5f));
    else          snprintf(out, 16, "%.2fV", v);
}

void fmt_freq(float hz, char *out)
{
    if (hz < 1.0f)          snprintf(out, 16, "--");
    else if (hz < 1000.0f)  snprintf(out, 16, "%.1fHz", hz);
    else if (hz < 1e6f)     snprintf(out, 16, "%.3fkHz", hz / 1e3f);
    else                    snprintf(out, 16, "%.2fMHz", hz / 1e6f);
}

// How many channels to sample, and which ADC input to start from.
//  DISP_CH1  : one channel, full sample rate, first input CH1
//  DISP_CH2  : one channel, full sample rate, first input CH2
//  DISP_BOTH : both channels in round robin, half the rate on each
//  DISP_CH1  : one channel, full sample rate, first input CH1
//  DISP_CH2  : one channel, full sample rate, first input CH2
//  DISP_BOTH : both channels in round robin, half the rate on each
//
// The trigger may watch a channel that is not displayed, in which case both are
// sampled and each runs at half the rate.  Triggering on a channel means reading it,
// so there is no way around that.
// The analogue channels that must be sampled, and the ADC input to start from.
//
//  * one displayed channel gives the full sample rate;
//  * a trigger on the other channel forces both to be sampled, halving the rate;
//  * an external trigger needs no analogue channel, so the displayed one keeps the
//    full rate (the ADC still runs, because it is what paces the logic capture).
void scope_channels(int *channels, int *first_input)
{
    const int disp = settings.disp;
    const int trig = settings.trig_ch;
    bool need1 = false, need2 = false;

    if (disp == DISP_CH1 || disp == DISP_BOTH) need1 = true;
    if (disp == DISP_CH2 || disp == DISP_BOTH) need2 = true;
    if (disp == DISP_LOGIC) { if (trig == TRIG_CH2) need2 = true; else need1 = true; }
    if (trig == TRIG_CH1) need1 = true;
    if (trig == TRIG_CH2) need2 = true;

    if (need1 && need2) { *channels = 2; *first_input = ADC_CHANNEL_CH1; }
    else if (need2)     { *channels = 1; *first_input = ADC_CHANNEL_CH2; }
    else                { *channels = 1; *first_input = ADC_CHANNEL_CH1; }
}

bool logic_mode(void)   { return settings.disp == DISP_LOGIC; }
bool want_digital(void) { return settings.disp == DISP_LOGIC || settings.trig_ch == TRIG_EXT; }

// True when nothing on screen or in the trigger needs the ADC: the display is the
// logic view and the trigger is a logic input.  The capture then runs at the PIO
// rate, far faster than the ADC allows.
bool logic_fast_mode(void)
{
    return settings.disp == DISP_LOGIC && settings.trig_ch == TRIG_EXT;
}

const timebase_t *scope_timebase(void)
{
    return logic_fast_mode() ? TB_FAST : TB;
}
// Which buffer lane holds a given input channel, or -1 if it was not sampled.
int lane_of_channel(int ch)
{
    for (int lane = 0; lane < cap_channels && lane < 2; ++lane) {
        if (cap_lane_channel[lane] == ch) return lane;
    }
    return -1;
}

const char *trigger_name(void)
{
    if (settings.trig_ch == TRIG_EXT) return "EXT";
    return settings.trig_ch == TRIG_CH2 ? "CH2" : "CH1";
}
const char *display_name(void)
{
    switch (settings.disp) {
        case DISP_CH2:  return "CH2";
        case DISP_BOTH: return "CH1+2";
        case DISP_LOGIC: return "LOGIC";
        default:        return "CH1";
    }
}

// Which buffer lanes are shown, and how many.  A single channel capture always
// lands in lane 0 of the buffer.
int displayed_channels(int *lane)
{
    if (settings.disp == DISP_LOGIC) return 0;   // no analogue traces
    int n = 0;
    if (settings.disp == DISP_CH1 || settings.disp == DISP_BOTH) {
        const int l = lane_of_channel(0);
        if (l >= 0) lane[n++] = l;
    }
    if (settings.disp == DISP_CH2 || settings.disp == DISP_BOTH) {
        const int l = lane_of_channel(1);
        if (l >= 0) lane[n++] = l;
    }
    if (n == 0) lane[n++] = 0;      // never return nothing
    return n;
}

// Default settings, used at power-up before anything is loaded from flash.
void scope_defaults(void)
{
    settings.tb_index = 3;        // 500 kS/s, 3072 samples across the screen
    settings.vdiv_index = 4;      // 1.0 V per division
    settings.mode = MODE_AUTO;
    settings.ac = 0;
    settings.rising = 1;
    settings.disp = DISP_CH1;
    settings.trig_ch = 0;         // trigger on the channel being displayed
    settings.trig_y = PLOT_CY;
    settings.pos_off = 0;
    touch_defaults();
    settings.cal = touch_get_cal();
}
