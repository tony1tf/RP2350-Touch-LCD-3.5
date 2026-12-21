// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Part of an oscilloscope for the Waveshare RP2350-Touch-LCD-3.5.  See README.md.
//
// Touch buttons, actions and touch calibration.
#include "scope.h"

struct button_t {
    int x, y, w, h;
    const char *label;
    uint8_t action;
};

enum {
    ACT_RUN = 1, ACT_TB_DOWN, ACT_TB_UP, ACT_VDIV_DOWN, ACT_VDIV_UP,
    ACT_POS_DOWN, ACT_POS_UP, ACT_EDGE, ACT_MODE, ACT_COUPLING,
    ACT_TRG_DOWN, ACT_TRG_UP, ACT_CH, ACT_SRC, ACT_CAL
};

static button_t buttons[16];   // 8 on the first row, 7 on the second, with headroom
static int button_count = 0;

static void add_button(int x, int y, int w, int h, const char *label, uint8_t action)
{
    // Guard the array: adding one button too many silently corrupted whatever
    // followed it in memory, which showed up as garbage on the last buttons.
    if (button_count >= (int)(sizeof(buttons) / sizeof(buttons[0]))) return;
    button_t &b = buttons[button_count++];
    b.x = x; b.y = y; b.w = w; b.h = h;
    b.label = label;
    b.action = action;
}

static const char *button_label(const button_t &b)
{
    switch (b.action) {
        case ACT_RUN:      return running ? "STOP" : "RUN";
        case ACT_EDGE:     return settings.rising ? "RISE" : "FALL";
        case ACT_MODE:     return settings.mode == MODE_AUTO ? "AUTO" :
                                  (settings.mode == MODE_NORMAL ? "NORM" : "SNGL");
        case ACT_COUPLING: return settings.ac ? "AC" : "DC";
        case ACT_CH:       return settings.disp == DISP_CH1 ? "CH1" :
                                  (settings.disp == DISP_CH2 ? "CH2" :
                                   (settings.disp == DISP_BOTH ? "CH1+2" : "LOGIC"));
        case ACT_SRC:      return settings.trig_ch == TRIG_CH1 ? "SRC1" :
                                  (settings.trig_ch == TRIG_CH2 ? "SRC2" : "EXT");
        default:           return b.label;
    }
}

void layout_buttons(void)
{
    button_count = 0;
    const int m = 3, gap = 3;
    const int w1 = (LCD_W - 2 * m - 7 * gap) / 8;   // eight buttons on the first row

    static const uint8_t acts1[8] = { ACT_RUN, ACT_TB_DOWN, ACT_TB_UP, ACT_VDIV_DOWN,
                                      ACT_VDIV_UP, ACT_POS_DOWN, ACT_POS_UP, ACT_SRC };
    static const char *labs1[8] = { "RUN", "T-", "T+", "V-", "V+", "POS-", "POS+", "SRC1" };
    for (int i = 0; i < 8; ++i) {
        add_button(m + i * (w1 + gap), CTRL1_Y, w1, BUTTON_H, labs1[i], acts1[i]);
    }

    const int w = (LCD_W - 2 * m - 6 * gap) / 7;   // seven on the second row

    static const uint8_t acts2[7] = { ACT_EDGE, ACT_MODE, ACT_COUPLING, ACT_TRG_DOWN,
                                      ACT_TRG_UP, ACT_CH, ACT_CAL };
    static const char *labs2[7] = { "RISE", "AUTO", "DC", "TRG-", "TRG+", "CH1", "CAL" };
    for (int i = 0; i < 7; ++i) {
        add_button(m + i * (w + gap), CTRL2_Y, w, BUTTON_H, labs2[i], acts2[i]);
    }
}

// A button whose setting is "on" is drawn inverted, so the state of the scope can
// be read at a glance: AC coupling, falling edge, a fixed trigger mode, and any
// channel other than CH1 alone.
static bool button_active(const button_t &b)
{
    switch (b.action) {
        case ACT_COUPLING: return settings.ac != 0;
        case ACT_EDGE:     return settings.rising == 0;
        case ACT_MODE:     return settings.mode != MODE_AUTO;
        case ACT_CH:       return settings.disp != DISP_CH1;
        case ACT_SRC:      return settings.trig_ch != TRIG_CH1;
        default:           return false;
    }
}

void show_buttons(void)
{
    for (int i = 0; i < button_count; ++i) {
        const button_t &b = buttons[i];
        const bool on = button_active(b);
        const uint16_t bg = on ? COL_WHITE : COL_BLACK;
        const uint16_t fg = on ? COL_BLACK : COL_WHITE;
        lcd_fill_rect(b.x, b.y, b.w, b.h, bg);
        lcd_rect(b.x, b.y, b.w, b.h, on ? COL_WHITE : COL_GREY);
        const char *label = button_label(b);
        const int tw = lcd_text_width(label);
        lcd_text(b.x + (b.w - tw) / 2, b.y + (b.h - lcd_line_h()) / 2, label, fg, bg);
    }
}

static bool hit(const button_t &b, int x, int y)
{
    return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h;
}

static void bump_timebase(int dir)
{
    int i = (int)settings.tb_index + dir;
    if (i < 0) i = 0;
    if (i > TB_COUNT - 1) i = TB_COUNT - 1;
    settings.tb_index = (uint8_t)i;
    invalidate_plot();
    acquiring = false;
}

static void apply_action(uint8_t action)
{
    switch (action) {
        case ACT_RUN:
            running = !running;
            if (running) acquiring = false;
            break;
        case ACT_TB_DOWN: bump_timebase(-1); break;
        case ACT_TB_UP:   bump_timebase(+1); break;
        case ACT_VDIV_DOWN:
            if (settings.vdiv_index > 0) --settings.vdiv_index;
            invalidate_plot();
            redraw_last();
            break;
        case ACT_VDIV_UP:
            if (settings.vdiv_index < VDIV_COUNT - 1) ++settings.vdiv_index;
            invalidate_plot();
            redraw_last();
            break;
        case ACT_POS_DOWN:                   // POS- moves the trace down
            settings.pos_off += pos_step();
            clamp_pos();
            invalidate_plot();
            redraw_last();
            break;
        case ACT_POS_UP:                     // POS+ moves the trace up
            settings.pos_off -= pos_step();
            clamp_pos();
            invalidate_plot();
            redraw_last();
            break;
        case ACT_EDGE:
            settings.rising = !settings.rising;
            redraw_last();
            break;
        case ACT_MODE:
            settings.mode = (uint8_t)((settings.mode + 1) % 3);
            if (settings.mode == MODE_SINGLE) { running = true; acquiring = false; }
            break;
        case ACT_COUPLING:
            settings.ac = !settings.ac;
            invalidate_plot();
            redraw_last();
            break;
        case ACT_TRG_DOWN:
            settings.trig_y += 6;
            if (settings.trig_y > PLOT_H - 2) settings.trig_y = PLOT_H - 2;
            redraw_last();
            break;
        case ACT_TRG_UP:
            settings.trig_y -= 6;
            if (settings.trig_y < 1) settings.trig_y = 1;
            redraw_last();
            break;
        case ACT_CH:
            settings.disp = (uint8_t)((settings.disp + 1) % 4);
            invalidate_plot();
            acquiring = false;          // restart with the new channel set
            have_data = false;          // the old capture no longer matches
            break;
        case ACT_SRC:
            settings.trig_ch = (uint8_t)((settings.trig_ch + 1) % 3);
            invalidate_plot();
            acquiring = false;          // the sampling set may change
            have_data = false;          // the old capture no longer matches
            break;
        case ACT_CAL:
            calibrate_touch();
            return;
        default:
            break;
    }
    mark_settings_changed();
    show_buttons();
}

void calibrate_touch(void)
{
    const int tx[2] = { 60, LCD_W - 60 };
    const int ty[2] = { 60, LCD_H - 60 };
    int rawx[2] = { 0, 0 }, rawy[2] = { 0, 0 };

    for (int i = 0; i < 2; ++i) {
        lcd_fill(COL_BLACK);
        lcd_text(10, 8, "TOUCH CALIBRATION", COL_WHITE, COL_BLACK);
        lcd_text(10, 8 + TEXT_H + 4, "Touch the centre of the cross", COL_GREY, COL_BLACK);
        lcd_text(10, 8 + 2 * (TEXT_H + 4), i == 0 ? "(top left)" : "(bottom right)",
                 COL_DGREY, COL_BLACK);
        lcd_hline(tx[i] - 12, ty[i], 25, COL_RED);
        lcd_vline(tx[i], ty[i] - 12, 25, COL_RED);

        int x = 0, y = 0;
        const uint32_t started = millis();
        while (!touch_read(x, y)) {
            delay(10);
            if (millis() - started > 30000) {
                lcd_text(10, 8 + 3 * (TEXT_H + 4), "timed out", COL_RED, COL_BLACK);
                delay(1500);
                return;
            }
        }
        int rx = 0, ry = 0;
        if (touch_read_raw(rx, ry)) { rawx[i] = rx; rawy[i] = ry; }
        while (touch_read(x, y)) delay(10);
        delay(250);
    }

    const float want_dx = (float)(tx[1] - tx[0]);
    const float want_dy = (float)(ty[1] - ty[0]);
    const float rdx = (float)(rawx[1] - rawx[0]);
    const float rdy = (float)(rawy[1] - rawy[0]);

    touch_cal_t c;
    c.ax = 1.0f; c.bx = 0.0f; c.ay = 1.0f; c.by = 0.0f;
    if (fabsf(rdx) >= fabsf(rdy)) {
        c.xsrc = 0; c.ysrc = 1;
        if (fabsf(rdx) > 1.0f) { c.ax = want_dx / rdx; c.bx = (float)tx[0] - c.ax * (float)rawx[0]; }
        if (fabsf(rdy) > 1.0f) { c.ay = want_dy / rdy; c.by = (float)ty[0] - c.ay * (float)rawy[0]; }
    } else {
        c.xsrc = 1; c.ysrc = 0;
        if (fabsf(rdy) > 1.0f) { c.ax = want_dx / rdy; c.bx = (float)tx[0] - c.ax * (float)rawy[0]; }
        if (fabsf(rdx) > 1.0f) { c.ay = want_dy / rdx; c.by = (float)ty[0] - c.ay * (float)rawx[0]; }
    }
    touch_set_cal(c);
    settings.cal = c;
    mark_settings_changed();

    lcd_fill(COL_BLACK);
    invalidate_plot();
    show_buttons();
    show_status();
    redraw_last();
}

void handle_touch(void)
{
    static bool was_down = false;
    static uint32_t last_drag_ms = 0;
    static bool plot_drag = false;
    static int drag_start_y = 0;
    static int drag_start_pos = 0;

    int x = 0, y = 0;
    const bool down = touch_read(x, y);

    if (down && !was_down) {
        bool handled = false;
        for (int i = 0; i < button_count; ++i) {
            if (hit(buttons[i], x, y)) {
                apply_action(buttons[i].action);
                handled = true;
                break;
            }
        }
        // Touching the plot starts a drag that moves the trace, as the position
        // control on a bench scope does.  The trigger level is set with TRG- / TRG+.
        plot_drag = !handled && x >= 0 && x < PLOT_W && y >= PLOT_Y && y < PLOT_Y + PLOT_H;
        if (plot_drag) {
            drag_start_y = y;
            drag_start_pos = settings.pos_off;
        }
    } else if (down && was_down && plot_drag) {
        if ((millis() - last_drag_ms) > 60) {
            last_drag_ms = millis();
            const float ppc = px_per_count();
            if (ppc > 0.0f) {
                settings.pos_off = drag_start_pos + (int)((float)(y - drag_start_y) / ppc);
                clamp_pos();
                mark_settings_changed();
                redraw_last();
            }
        }
    } else if (!down) {
        plot_drag = false;
    }
    was_down = down;
}
