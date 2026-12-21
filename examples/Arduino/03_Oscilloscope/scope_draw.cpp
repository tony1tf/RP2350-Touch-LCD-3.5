// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
// Drawing.  There is no frame buffer: each sweep redraws only the columns whose
// waveform changed, which keeps RAM use low and the SPI traffic small.
#include "scope.h"

static const uint16_t COL_TRACE1 = 0x07E0;   // green
static const uint16_t COL_TRACE2 = 0xFFE0;   // yellow

// What is currently on screen, per lane and column.
static int16_t col_top[LOGIC_INPUTS][PLOT_W];
static int16_t col_bot[LOGIC_INPUTS][PLOT_W];
static bool cols_valid = false;
static int trig_marker_y = -1;

// Value that maps to the middle of the plot for each lane.
float lane_zero_value[2] = { 0.0f, 0.0f };

static char line1[CHARS_PER_LINE + 4], line2[CHARS_PER_LINE + 4];
static char line3[CHARS_PER_LINE + 4];
static char prev1[CHARS_PER_LINE + 4], prev2[CHARS_PER_LINE + 4];
static char prev3[CHARS_PER_LINE + 4];

void draw_graticule_all(void)
{
    lcd_fill_rect(0, PLOT_Y, PLOT_W, PLOT_H, COL_BLACK);
    for (int x = 0; x < PLOT_W; x += PXDIV_X) lcd_vline(x, PLOT_Y, PLOT_H, COL_DIM);
    for (int y = 0; y < PLOT_H; y += PXDIV_Y) {
        for (int x = 0; x < PLOT_W; x += 2) lcd_pixel(x, PLOT_Y + y, COL_DIM);
    }
    for (int x = 0; x < PLOT_W; x += 2) lcd_pixel(x, PLOT_Y + PLOT_CY, COL_DGREY);
}

void invalidate_plot(void)
{
    prev1[0] = prev2[0] = prev3[0] = 0;   // force the status lines to be redrawn
    cols_valid = false;
    trig_marker_y = -1;
    for (int lane = 0; lane < LOGIC_INPUTS; ++lane)
        for (int x = 0; x < PLOT_W; ++x) { col_top[lane][x] = 1; col_bot[lane][x] = 0; }
}

static void restore_grid(int x, int y0, int y1)
{
    if (y0 < 0) y0 = 0;
    if (y1 > PLOT_H - 1) y1 = PLOT_H - 1;
    if (y0 > y1) return;

    if ((x % PXDIV_X) == 0) {
        lcd_vline(x, PLOT_Y + y0, y1 - y0 + 1, COL_DIM);
        return;
    }
    if (y0 <= PLOT_CY && y1 >= PLOT_CY && (x & 1) == 0) {
        lcd_pixel(x, PLOT_Y + PLOT_CY, COL_DGREY);
    }
    int y = ((y0 + PXDIV_Y - 1) / PXDIV_Y) * PXDIV_Y;
    for (; y <= y1; y += PXDIV_Y) lcd_pixel(x, PLOT_Y + y, COL_DIM);
}

// Erases the old waveform in one column and puts the graticule back.  With two
// channels shown, the other lane is redrawn afterwards by the caller.
static void erase_column(int lane, int x)
{
    if (!cols_valid) return;
    if (col_top[lane][x] > col_bot[lane][x]) return;
    const int y0 = col_top[lane][x], y1 = col_bot[lane][x];
    lcd_vline(x, PLOT_Y + y0, y1 - y0 + 1, COL_BLACK);
    restore_grid(x, y0, y1);
    col_top[lane][x] = 1;
    col_bot[lane][x] = 0;
}

static void draw_column(int lane, int x, int y0, int y1, uint16_t colour)
{
    if (y0 > y1) { const int t = y0; y0 = y1; y1 = t; }
    if (y0 < 0) y0 = 0;
    if (y1 > PLOT_H - 1) y1 = PLOT_H - 1;
    lcd_vline(x, PLOT_Y + y0, y1 - y0 + 1, colour);
    col_top[lane][x] = (int16_t)y0;
    col_bot[lane][x] = (int16_t)y1;
}

// Average of each lane over the capture, or the ADC mid scale when DC coupled.
void update_lane_zeroes(void)
{
    if (logic_mode()) return;           // no analogue trace to centre
    lane_zero_value[0] = display_zero();
    lane_zero_value[1] = display_zero();
    if (!settings.ac) return;

    int lane[2] = { 0, 0 };
    const int shown = displayed_channels(lane);
    for (int l = 0; l < shown; ++l) {
        double sum = 0.0;
        for (uint32_t i = 0; i < cap_n; ++i) sum += cap_at(i, lane[l]);
        const float mean = (float)(sum / (double)cap_n);
        lane_zero_value[lane[l]] = mean + (float)settings.pos_off;
    }
}

// Draws the logic inputs instead of the analogue trace: one row per input, with a
// vertical mark wherever a column contains a transition, so short edges stay visible.
static void update_logic(void)
{
    static const uint16_t colours[LOGIC_INPUTS] = { COL_GREEN, COL_YELLOW, COL_CYAN, COL_ORANGE };
    const uint32_t w = (cap_w <= cap_n) ? cap_w : cap_n;
    const int band = PLOT_H / (LOGIC_INPUTS + 1);

    if (!cols_valid) {
        draw_graticule_all();
        cols_valid = true;
        for (int l = 0; l < LOGIC_INPUTS; ++l)
            for (int x = 0; x < PLOT_W; ++x) { col_top[l][x] = 1; col_bot[l][x] = 0; }
        trig_marker_y = -1;
    }

    for (int lane = 0; lane < LOGIC_INPUTS; ++lane) {
        const uint16_t mask = logic_mask(lane);
        const int low_y = band * (lane + 1);
        const int high_y = low_y - band / 2;

        for (int x = 0; x < PLOT_W; ++x) {
            const uint32_t i0 = disp_start + (uint32_t)((uint64_t)x * w / PLOT_W);
            uint32_t i1 = disp_start + (uint32_t)((uint64_t)(x + 1) * w / PLOT_W);
            if (i1 <= i0) i1 = i0 + 1;
            if (i1 > disp_start + w) i1 = disp_start + w;

            bool high = false, low = false;
            for (uint32_t i = i0; i < i1; ++i) {
                if (cap_dig[i] & mask) high = true; else low = true;
            }
            const bool level = (cap_dig[i0] & mask) != 0;
            int top = level ? high_y : low_y;
            int bottom = top;
            if (high && low) { top = high_y; bottom = low_y; }   // an edge in this column

            if (col_top[lane][x] != top || col_bot[lane][x] != bottom) {
                erase_column(lane, x);
                draw_column(lane, x, top, bottom, colours[lane]);
            }
        }
    }

    // Label each row with its GPIO number, so it is obvious which pin a trace
    // belongs to.  Drawn after the traces, and every sweep, so they stay readable.
    for (int lane = 0; lane < LOGIC_INPUTS; ++lane) {
        char lab[8];
        snprintf(lab, sizeof(lab), "%d", logic_pin[lane]);
        const int low_y = band * (lane + 1);
        lcd_text(2, PLOT_Y + low_y - lcd_line_h(), lab, colours[lane], COL_BLACK);
    }
}

void update_waveform(void)
{
    if (logic_mode()) { update_logic(); return; }

    if (!cols_valid) {
        draw_graticule_all();
        cols_valid = true;
        for (int l2 = 0; l2 < LOGIC_INPUTS; ++l2)
            for (int x = 0; x < PLOT_W; ++x) { col_top[l2][x] = 1; col_bot[l2][x] = 0; }
        trig_marker_y = -1;
    }

    int lane[2] = { 0, 0 };
    const int shown = displayed_channels(lane);
    const uint32_t w = (cap_w <= cap_n) ? cap_w : cap_n;
    const float ppc = px_per_count();

    for (int l = 0; l < shown; ++l) {
        // Colour by channel, not by lane, so CH1 stays green however the
        // channels happened to be sampled.
        const uint16_t colour = (cap_lane_channel[lane[l]] == 0) ? COL_TRACE1 : COL_TRACE2;
        const float zero = lane_zero_value[lane[l]];
        int prev_y = -1;

        for (int x = 0; x < PLOT_W; ++x) {
            const uint32_t i0 = disp_start + (uint32_t)((uint64_t)x * w / PLOT_W);
            uint32_t i1 = disp_start + (uint32_t)((uint64_t)(x + 1) * w / PLOT_W);
            if (i1 <= i0) i1 = i0 + 1;
            if (i1 > disp_start + w) i1 = disp_start + w;

            int vmin = 4095, vmax = 0;
            for (uint32_t i = i0; i < i1; ++i) {
                const int v = (int)cap_at(i, lane[l]);
                if (v < vmin) vmin = v;
                if (v > vmax) vmax = v;
            }

            int y_top = PLOT_CY - (int)(((float)vmax - zero) * ppc);
            int y_bot = PLOT_CY - (int)(((float)vmin - zero) * ppc);
            if (prev_y >= 0) {
                if (y_top > prev_y) y_top = prev_y;
                if (y_bot < prev_y) y_bot = prev_y;
            }
            if (y_top < 0) y_top = 0;
            if (y_bot > PLOT_H - 1) y_bot = PLOT_H - 1;
            if (y_top > PLOT_H - 1) y_top = PLOT_H - 1;
            if (y_bot < 0) y_bot = 0;
            prev_y = (y_top + y_bot) / 2;

            if (col_top[l][x] != y_top || col_bot[l][x] != y_bot) {
                erase_column(l, x);
                draw_column(l, x, y_top, y_bot, colour);
            }
        }
    }
}

void update_trigger_marker(void)
{
    if (trig_marker_y == settings.trig_y) return;
    if (trig_marker_y >= 0) {
        for (int x = 0; x < PLOT_W; x += 4) {
            lcd_pixel(x, PLOT_Y + trig_marker_y, COL_BLACK);
            restore_grid(x, trig_marker_y, trig_marker_y);
        }
    }
    for (int x = 0; x < PLOT_W; x += 4) lcd_pixel(x, PLOT_Y + settings.trig_y, COL_ORANGE);
    trig_marker_y = settings.trig_y;
}

// A status line is drawn as fixed width text.  Without this, a line that became
// shorter than the one before it leaves the tail of the old text on screen (stray
// letters after TRIG, for example).  Padding with spaces overwrites it.
static void pad_line(char *s, size_t size)
{
    size_t n = strlen(s);
    while (n + 1 < size && n < (size_t)CHARS_PER_LINE) s[n++] = ' ';
    s[n] = 0;
}

// Row three has more measurements than fit across the screen, so the text scrolls
// across it one character at a time and wraps round with a gap between repeats.
// The trigger state moved to row one so it is always visible.
#define SCROLL_MS  200
#define SCROLL_GAP 6

static char line3_src[128];
static int  scroll_pos = 0;
static uint32_t scroll_last_ms = 0;

static void build_line3(void)
{
    char v1[16], v2[16], fq[16], mn[16], mx[16], av[16];
    fmt_volt(stat_vpp, v1);
    fmt_volt(stat_vpp2, v2);
    fmt_freq(stat_freq, fq);
    fmt_volt(stat_vmin, mn);
    fmt_volt(stat_vmax, mx);
    fmt_volt(stat_vmean, av);

    if (settings.disp == DISP_BOTH)
        snprintf(line3_src, sizeof(line3_src),
                 "Vpp1 %s  Vpp2 %s  f %s  Vmin %s  Vmax %s  Vav %s  duty %.0f%%",
                 v1, v2, fq, mn, mx, av, (double)stat_duty);
    else
        snprintf(line3_src, sizeof(line3_src),
                 "Vpp %s  f %s  Vmin %s  Vmax %s  Vav %s  duty %.0f%%",
                 v1, fq, mn, mx, av, (double)stat_duty);
}

// Puts the next window of the measurements into line3, exactly one screen wide so
// no old characters can survive on the row.
static void compose_line3(void)
{
    const int n = (int)strlen(line3_src);
    const int loop = n + SCROLL_GAP;
    if (n <= 0) { line3[0] = 0; return; }

    int k = scroll_pos % loop;
    for (int i = 0; i < CHARS_PER_LINE; ++i) {
        line3[i] = (k < n) ? line3_src[k] : ' ';
        if (++k >= loop) k = 0;
    }
    line3[CHARS_PER_LINE] = 0;
}

void show_status(void)
{
    char t[16];
    const int y1 = 3, y2 = 3 + TEXT_H + 2, y3 = 3 + 2 * (TEXT_H + 2);

    // In AUTO mode the display free-runs when no trigger is found, so say so
    // rather than "no trig".
    const char *trig_txt = stat_trig ? "TRIG" :
                           ((settings.mode == MODE_AUTO) ? "AUTO" : "no trig");

    snprintf(line1, sizeof(line1), "%s %s %s %s %.2fV/d  %s",
             running ? "RUN" : "STOP",
             settings.mode == MODE_AUTO ? "AUTO" : (settings.mode == MODE_NORMAL ? "NORM" : "SNGL"),
             settings.rising ? "RISE" : "FALL",
             settings.ac ? "AC" : "DC",
             (double)VPERDIV[settings.vdiv_index], trig_txt);
    pad_line(line1, sizeof(line1));

    fmt_time(sec_per_div(), t);
    const uint32_t rate = capture_actual_rate();
    char rt[16];
    if (rate >= 1000000u) snprintf(rt, sizeof(rt), "%.1f MS/s", (double)rate / 1e6);
    else                  snprintf(rt, sizeof(rt), "%lu kS/s", (unsigned long)((rate + 500) / 1000));
    snprintf(line2, sizeof(line2), "%s/div %s %s trig %s", t, rt, display_name(),
             trigger_name());
    pad_line(line2, sizeof(line2));

    if (logic_mode()) {
        const int word = logic_word_at_trigger();
        char bits[LOGIC_INPUTS + 1];
        for (int i = 0; i < LOGIC_INPUTS; ++i)
            bits[i] = (word & logic_mask(i)) ? '1' : '0';
        bits[LOGIC_INPUTS] = 0;
        snprintf(line3, sizeof(line3), "levels %s  word %04X", bits, (unsigned)(word & 0xFFFF));
        pad_line(line3, sizeof(line3));
    } else {
        build_line3();
        compose_line3();
    }

    if (strcmp(line1, prev1) != 0) { lcd_text(2, y1, line1, COL_CYAN, COL_BLACK); strcpy(prev1, line1); }
    if (strcmp(line2, prev2) != 0) { lcd_text(2, y2, line2, COL_WHITE, COL_BLACK); strcpy(prev2, line2); }
    if (strcmp(line3, prev3) != 0) { lcd_text(2, y3, line3, COL_WHITE, COL_BLACK); strcpy(prev3, line3); }
}

// Called from the main loop: advances the scroll a character every SCROLL_MS and
// redraws row three.  Idle in logic mode, where row three does not scroll.
void status_tick(void)
{
    if (logic_mode()) return;
    const uint32_t now = millis();
    if (now - scroll_last_ms < SCROLL_MS) return;
    scroll_last_ms = now;

    build_line3();
    const int loop = (int)strlen(line3_src) + SCROLL_GAP;
    if (loop <= SCROLL_GAP) return;
    scroll_pos = (scroll_pos + 1) % loop;
    compose_line3();

    const int y3 = 3 + 2 * (TEXT_H + 2);
    if (strcmp(line3, prev3) != 0) { lcd_text(2, y3, line3, COL_WHITE, COL_BLACK); strcpy(prev3, line3); }
}

void redraw_last(void)
{
    if (!have_data) return;
    process_capture();
    show_status();
}
