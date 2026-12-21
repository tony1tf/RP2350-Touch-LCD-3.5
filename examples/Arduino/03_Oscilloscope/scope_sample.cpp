// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
// Capture handling: one sweep at a time, triggered in software.
//
// Two channels can be sampled at once (the ADC takes turns between them), so the
// buffer is interleaved and sample i of a lane is cap_buf[i * cap_channels + lane].
// The trigger may watch a channel that is not displayed; sampling follows whichever
// channels the display and the trigger between them need.
#include "scope.h"

// The lane the trigger works on, and the lane the measurements are reported from.
static int trigger_lane(void)
{
    const int lane = lane_of_channel(settings.trig_ch);
    return (lane >= 0) ? lane : 0;
}

void start_acquisition(void)
{
    // In digital-only mode nothing needs the ADC, so the faster time base table is
    // used and the capture runs at the PIO rate.
    const bool fast = logic_fast_mode();
    const timebase_t *tb = scope_timebase();

    int channels = 1, first = ADC_CHANNEL_CH1;
    if (!fast) scope_channels(&channels, &first);
    cap_channels = channels;

    cap_w = tb[settings.tb_index].w;

    // The trigger is searched for in the samples before the display window, so that
    // window has to be long enough in time to contain an edge of the signal: at 20 MS/s
    // a third of a screen is only 8 us, which misses a 10 kHz square wave entirely.
    // Ask for at least 250 us of search window, and more at the fast rates.
    const uint32_t fs = tb[settings.tb_index].fs;
    const uint32_t min_window = fs / 4000u;          // 250 us worth of samples
    cap_n = cap_w + cap_w / 3;
    if (cap_n < cap_w + min_window) cap_n = cap_w + min_window;
    if (cap_n > CAP_MAX) cap_n = CAP_MAX;
    if (cap_n < cap_w) cap_n = cap_w;

    capture_start(tb[settings.tb_index].fs, cap_n, first, want_digital(), !fast);
    acquiring = true;
}

// First sample of the trigger channel that crosses the level in the chosen
// direction, leaving at least a whole screen of samples after it.
bool find_trigger(uint32_t n, uint32_t w, float level, bool rising)
{
    if (n <= w) return false;

    // An external trigger watches the first logic input, so the analogue channel
    // keeps the full sample rate.  The logic inputs are captured one reading per
    // sample, so this is the same edge search as the analogue one below.
    if (settings.trig_ch == TRIG_EXT && cap_has_dig) {
        const uint16_t mask = logic_mask(0);
        const uint32_t limit = n - w;
        bool high = (cap_dig[0] & mask) != 0;
        for (uint32_t i = 1; i <= limit; ++i) {
            const bool now = (cap_dig[i] & mask) != 0;
            if (now != high) {
                if (now == rising) { disp_start = i; return true; }
                high = now;
            }
        }
        return false;
    }
    const int lane = trigger_lane();
    const uint32_t limit = n - w;
    bool above = ((float)cap_at(0, lane) >= level);

    for (uint32_t i = 1; i <= limit; ++i) {
        const float v = (float)cap_at(i, lane);
        if (!above && v >= level) {
            if (rising) { disp_start = i; return true; }
            above = true;
        } else if (above && v < level) {
            if (!rising) { disp_start = i; return true; }
            above = false;
        }
    }
    return false;
}

// Measures one lane.  The numbers shown on screen come from the trigger channel,
// because that is the one whose timing the trace is locked to.
static void measure_lane(int lane, uint32_t start, uint32_t w, float zero,
                         bool primary, float *vpp_out)
{
    int vmin = 4095, vmax = 0;
    double sum = 0.0;
    uint32_t above = 0, rising = 0;
    bool was_above = false;

    for (uint32_t i = 0; i < w; ++i) {
        const int v = (int)cap_at(start + i, lane);
        if (v < vmin) vmin = v;
        if (v > vmax) vmax = v;
        sum += v;
        if ((float)v >= zero) {
            ++above;
            if (!was_above) ++rising;
            was_above = true;
        } else {
            was_above = false;
        }
    }

    const float fs = (float)capture_actual_rate();
    const float vmin_v = (float)vmin * VOLTS_PER_COUNT;
    const float vmax_v = (float)vmax * VOLTS_PER_COUNT;
    *vpp_out = vmax_v - vmin_v;

    if (primary) {
        stat_vmin  = vmin_v;
        stat_vmax  = vmax_v;
        stat_vpp   = vmax_v - vmin_v;
        stat_vmean = (float)(sum / (double)w) * VOLTS_PER_COUNT;
        stat_freq  = (w > 0) ? ((float)rising * fs / (float)w) : 0.0f;
        stat_duty  = (w > 0) ? (100.0f * (float)above / (float)w) : 0.0f;
    }
}

// The logic reading at the trigger point, for the status line in logic mode.
int logic_word_at_trigger(void)
{
    return cap_has_dig ? (int)cap_dig[disp_start] : 0;
}

void measure(void)
{
    if (logic_mode()) return;      // digital traces carry no analogue numbers
    int lane[2] = { 0, 0 };
    const int shown = displayed_channels(lane);
    const uint32_t w = (cap_w <= cap_n) ? cap_w : cap_n;
    const int tl = trigger_lane();

    float vpp = 0.0f;
    measure_lane(tl, disp_start, w, lane_zero_value[tl], true, &vpp);

    // With two traces, report the peak to peak of the other one as well.
    stat_vpp2 = 0.0f;
    if (shown > 1) {
        const int other = (lane[0] == tl) ? lane[1] : lane[0];
        float vpp2 = 0.0f;
        measure_lane(other, disp_start, w, lane_zero_value[other], false, &vpp2);
        stat_vpp2 = vpp2;
    }
}

// Places the trigger point in the sweep just captured.  Returns true when the
// trigger fired; the sweep then starts at the edge, otherwise it starts at 0.
bool trigger_sweep(void)
{
    const uint32_t w = (cap_w <= cap_n) ? cap_w : cap_n;

    update_lane_zeroes();

    const float level = lane_zero_value[trigger_lane()] +
                        (float)(PLOT_CY - settings.trig_y) / px_per_count();

    stat_trig = find_trigger(cap_n, w, level, settings.rising);
    if (!stat_trig) disp_start = 0;
    return stat_trig;
}

void process_capture(void)
{
    trigger_sweep();
    measure();
    update_waveform();
    update_trigger_marker();
}
