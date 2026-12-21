// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Pin assignments, panel initialisation values and touch controller registers in
// this file come from Waveshare's example package for this board, which is
// licensed under the Apache License 2.0.  See NOTICE.
//
// ADC capture for the oscilloscope: the RP2350B ADC in free-running mode, paced by
// its own clock divider, with DMA filling a buffer.  One or two channels can be
// sampled, in which case the ADC cycles between them and the buffer is interleaved.
#ifndef CAPTURE_H
#define CAPTURE_H

#include <Arduino.h>

// Signal inputs.  On the RP2350B the ADC channels are GPIO40..GPIO47, so these must
// be ADC-capable header pins; GP40 is used by the board itself (SYS_OUT).
#define ADC_GPIO_CH1  41
#define ADC_GPIO_CH2  42
#define ADC_CHANNEL_CH1 (ADC_GPIO_CH1 - 40)
#define ADC_CHANNEL_CH2 (ADC_GPIO_CH2 - 40)

#define CAP_MAX       8192      // samples per channel
#define ADC_VREF_MV   3300
#define ADC_FULLSCALE 4096

extern uint16_t cap_buf[CAP_MAX * 2];
extern uint16_t cap_dig[CAP_MAX];   // one GPIO reading per sample, when asked for
extern bool cap_has_dig;            // true when the last capture stored them

// Logic analyser inputs.  They are sampled alongside the analogue channel, one
// reading per analogue sample, so the digital traces stay aligned with it.  They
// must be pins of the high GPIO bank (32..47) because that is the register the
// DMA reads; change them to suit your wiring.
#define LOGIC_INPUTS 4
extern const int logic_pin[LOGIC_INPUTS];

// The bit a given logic input occupies in a captured sample.  The PIO
// reads the inputs in order, so input i is bit i (the pins must be
// consecutive, starting at logic_pin[0]).
static inline uint16_t logic_mask(int i) { return (uint16_t)(1u << i); }
extern int cap_channels;
extern int cap_lane_channel[2];  // physical channel held in each buffer lane

void capture_begin(void);

// rate_per_channel is the sample rate wanted on each channel; it is quantised, so
// use capture_actual_rate() to find out what was really set.
// with_analogue = false runs the logic capture only: no ADC setup, and the sample rate
// is set by the PIO's own clock divider.  Used for digital-only captures.
void capture_start(uint32_t rate_per_channel_hz, uint32_t count_per_channel,
                   int first_input, bool with_digital, bool with_analogue = true);
void capture_abort(void);          // stop a capture that is in flight
bool capture_done(void);
void capture_wait(void);
uint32_t capture_actual_rate(void);

// Sample i of channel ch out of the capture buffer.
static inline uint16_t cap_at(uint32_t i, int ch)
{
    return cap_buf[i * (uint32_t)cap_channels + (uint32_t)ch];
}

#endif
