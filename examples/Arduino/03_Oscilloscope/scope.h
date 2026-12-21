// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
// Shared declarations for the RP2350-Touch-LCD-3.5 oscilloscope.
#ifndef SCOPE_H
#define SCOPE_H

#include <Arduino.h>

#include "capture.h"
#include "display.h"
#include "font_aa.h"
#include "touch.h"

// Text metrics come from the generated anti-aliased font.
#define TEXT_H     FONT_CELL_H                    // one text line, 19 px
#define CHAR_W     (FONT_CELL_W + 1)              // 12 px per character
#define CHARS_PER_LINE (LCD_W / CHAR_W)            // 40 characters across
// Screen layout: three status lines, the plot, then two rows of touch buttons.
#define STATUS_LINES 3
#define STATUS_H   (STATUS_LINES * TEXT_H + 8)      // 65
#define PLOT_X     0
#define PLOT_Y     STATUS_H
#define PLOT_W     LCD_W
#define DIV_X      10
#define DIV_Y      8
#define PXDIV_X    (PLOT_W / DIV_X)                 // 48
#define PXDIV_Y    24
#define PLOT_H     (PXDIV_Y * DIV_Y)                // 192
#define PLOT_CY    (PXDIV_Y * 4)                    // 96, a graticule line

// Two rows of touch buttons, each just tall enough for the text plus a one pixel
// border above and below it, so the plot keeps as much of the screen as possible.
#define BUTTON_H   (TEXT_H + 2)                     // 21 = 19 px text + 2 px border
#define CTRL1_Y    (PLOT_Y + PLOT_H + 6)            // 263
#define CTRL2_Y    (CTRL1_Y + BUTTON_H + 4)         // 288, last row ends at 309

struct timebase_t {
    uint32_t fs;
    uint16_t w;
};

extern const timebase_t TB[];
extern const timebase_t TB_FAST[];   // digital-only capture, much faster
extern const int TB_COUNT;
extern const float VPERDIV[];
extern const int VDIV_COUNT;

#define VOLTS_PER_COUNT (3.3f / 4096.0f)
#define COUNTS_PER_VOLT (1.0f / VOLTS_PER_COUNT)

enum { MODE_AUTO = 0, MODE_NORMAL = 1, MODE_SINGLE = 2 };
enum { DISP_CH1 = 0, DISP_CH2 = 1, DISP_BOTH = 2, DISP_LOGIC = 3 };
enum { TRIG_CH1 = 0, TRIG_CH2 = 1, TRIG_EXT = 2 };

struct settings_t {
    uint8_t tb_index;
    uint8_t vdiv_index;
    uint8_t mode;
    uint8_t ac;
    uint8_t rising;
    uint8_t disp;               // DISP_CH1, DISP_CH2 or DISP_BOTH
    uint8_t trig_ch;            // 0 = trigger on CH1, 1 = trigger on CH2
    int16_t trig_y;
    int16_t pos_off;
    touch_cal_t cal;
};

extern settings_t settings;

extern bool running;
extern bool acquiring;
extern bool have_data;
extern bool settings_dirty;
extern uint32_t settings_changed_ms;
extern uint32_t cap_w;
extern uint32_t cap_n;
extern uint32_t disp_start;

extern bool stat_trig;
extern float stat_vmin, stat_vmax, stat_vpp, stat_vmean, stat_freq, stat_duty;
extern float stat_vpp2;

// Small helpers
float shown_seconds(void);
float sec_per_div(void);
float counts_per_div(void);
float px_per_count(void);
float display_zero(void);
void fmt_time(float sec, char *out);
void fmt_volt(float v, char *out);
void fmt_freq(float hz, char *out);
void mark_settings_changed(void);
int pos_step(void);
void clamp_pos(void);
void scope_defaults(void);
bool load_settings(void);
void save_settings_now(void);

// Which channels are sampled, and at which ADC input: DISP_BOTH samples two.
void scope_channels(int *channels, int *first_input);
int lane_of_channel(int ch);
const char *trigger_name(void);
const char *display_name(void);
int displayed_channels(int *lane);

// Sampling and one sweep
void start_acquisition(void);
bool find_trigger(uint32_t n, uint32_t w, float level, bool rising);
void measure(void);
void update_lane_zeroes(void);
extern float lane_zero_value[2];
bool trigger_sweep(void);      // returns true when the trigger fired
void process_capture(void);

// Drawing
void draw_graticule_all(void);
void invalidate_plot(void);
void update_waveform(void);
void update_trigger_marker(void);
void show_status(void);
void status_tick(void);      // advances the scrolling measurements row
void redraw_last(void);

// User interface
void layout_buttons(void);
void show_buttons(void);
void handle_touch(void);
void calibrate_touch(void);
bool logic_mode(void);        // the digital inputs are what is displayed
bool want_digital(void);      // the capture must also store the logic inputs
bool logic_fast_mode(void);   // digital only: no analogue channel needed
const timebase_t *scope_timebase(void);   // table in use
int  logic_word_at_trigger(void);

#endif
