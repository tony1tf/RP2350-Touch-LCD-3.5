// SPDX-License-Identifier: Apache-2.0
// Copyright 2026 tony1tf
//
// Pin assignments, panel initialisation values and touch controller registers in
// this file come from Waveshare's example package for this board, which is
// licensed under the Apache License 2.0.  See NOTICE.
//
#include "capture.h"

#include <hardware/adc.h>
#include <hardware/clocks.h>
#include <hardware/gpio.h>
#include <hardware/pio.h>
#include <hardware/structs/sio.h>
#include <hardware/dma.h>

// The ADC clock on this chip is 48 MHz and a conversion takes 96 ADC clock cycles,
// so one channel runs at 48e6 / (96 * (1 + divider)), and with two channels each
// runs at half that.
static const uint32_t ADC_CLOCK_HZ = 48000000;
static const uint32_t CYCLES_PER_SAMPLE = 96;

uint16_t cap_buf[CAP_MAX * 2];
uint16_t cap_dig[CAP_MAX];
bool cap_has_dig = false;

const int logic_pin[LOGIC_INPUTS] = { 43, 44, 45, 46 };
int cap_channels = 1;
int cap_lane_channel[2] = { 0, -1 };

static int dma_chan = -1;
static int dma_dig = -1;

// The logic inputs are sampled by a PIO state machine, because the DMA cannot read
// the SIO GPIO registers on this chip (the SIO block is accessible to processor
// load/store only).  A PIO state machine can read the pins; the DMA reads the
// samples from its RX FIFO.
static PIO  logic_pio = pio0;
static uint logic_sm = 0;
static uint logic_off = 0;
static bool logic_ready = false;
static uint16_t logic_instr[1];
static pio_program_t logic_prog;
static uint32_t actual_rate = 0;
static bool running = false;
static uint32_t started_ms = 0;
static uint32_t pending_samples = 0;

uint32_t capture_actual_rate(void) { return actual_rate; }

static void drain_fifo(void)
{
    // Empty anything left in the ADC FIFO so the next capture starts cleanly.
    for (int i = 0; i < 16 && !(adc_hw->fcs & ADC_FCS_EMPTY_BITS); ++i) {
        (void)adc_hw->fifo;
    }
}

void capture_begin(void)
{
    adc_init();
    adc_gpio_init(ADC_GPIO_CH1);
    adc_gpio_init(ADC_GPIO_CH2);

    // enable FIFO, assert DREQ when there is a sample, no 8-bit shift, no error bit
    adc_fifo_setup(true, true, 1, false, false);

    // Logic inputs: inputs with a pull-down, so an unconnected pin reads as a steady
    // low rather than noise, and a connection to 3V3 reads as a clean high.
    for (int i = 0; i < LOGIC_INPUTS; ++i) {
        gpio_init(logic_pin[i]);
        gpio_set_dir(logic_pin[i], GPIO_IN);
        gpio_pull_down(logic_pin[i]);
    }

    dma_chan = dma_claim_unused_channel(true);
    dma_dig = dma_claim_unused_channel(true);

    // Logic inputs through PIO.  The PIO sees 32 pins at a time: a GPIO base of 16
    // makes its pins 0..31 map to GPIO 16..47, which covers the logic inputs.
    if (pio_set_gpio_base(logic_pio, 16) != PICO_OK) {
        logic_pio = pio1;
        pio_set_gpio_base(logic_pio, 16);
    }
    logic_sm = (uint)pio_claim_unused_sm(logic_pio, true);

    // One instruction, repeated: sample the four inputs into the shift register.
    // Autopush (every 4 bits) appends one sample to the RX FIFO without any more
    // instructions.  The 31 cycle delay fields the timing; the clock divider below
    // scales it to the sample rate.
    logic_instr[0] = (uint16_t)(pio_encode_in(pio_pins, LOGIC_INPUTS) | (31u << 8));
    logic_prog.instructions = logic_instr;
    logic_prog.length = 1;
    logic_prog.origin = -1;
    logic_prog.pio_version = 0;
#if PICO_PIO_VERSION > 0
    logic_prog.used_gpio_ranges = 0x04;      // the pins are in the 32..47 range
#endif
    logic_off = (uint)pio_add_program(logic_pio, &logic_prog);

    pio_sm_config c = pio_get_default_sm_config();
    sm_config_set_wrap(&c, logic_off, logic_off);
    sm_config_set_in_pins(&c, logic_pin[0]);
    // Shift left so each 4 bit sample lands in the low nibble, and push
    // automatically when the nibble is full.
    sm_config_set_in_shift(&c, false, true, LOGIC_INPUTS);
    pio_sm_init(logic_pio, logic_sm, logic_off, &c);
    for (int i = 0; i < LOGIC_INPUTS; ++i) pio_gpio_init(logic_pio, logic_pin[i]);
    logic_ready = true;
}

// Stops the ADC and cancels any transfer in flight.  Reconfiguring the channel and
// the DMA while a capture is still running leaves the DMA in an unusable state.
void capture_abort(void)
{
    if (dma_chan < 0) return;
    if (logic_ready) pio_sm_set_enabled(logic_pio, logic_sm, false);
    adc_run(false);
    dma_channel_abort(dma_chan);
    if (dma_dig >= 0) dma_channel_abort(dma_dig);
    hw_clear_bits(&adc_hw->fcs, ADC_FCS_UNDER_BITS | ADC_FCS_OVER_BITS);
    running = false;
}

void capture_start(uint32_t rate_per_channel_hz, uint32_t count_per_channel,
                   int first_input, bool with_digital, bool with_analogue)
{
    capture_abort();
    if (count_per_channel == 0) count_per_channel = 1;
    if (count_per_channel > CAP_MAX) count_per_channel = CAP_MAX;
    if (rate_per_channel_hz == 0) rate_per_channel_hz = 1;

    if (with_analogue) {
        // Nearest achievable rate per channel, then the divider that produces it.
        const uint32_t want = rate_per_channel_hz * (uint32_t)cap_channels;
        uint32_t div = (ADC_CLOCK_HZ + (want * CYCLES_PER_SAMPLE) - 1) / (want * CYCLES_PER_SAMPLE);
        if (div > 0) div -= 1;
        if (div > 65535) div = 65535;
        actual_rate = ADC_CLOCK_HZ / (CYCLES_PER_SAMPLE * (div + 1) * (uint32_t)cap_channels);
        adc_set_clkdiv((float)div);

        // Round robin cycles through the requested channels; select the first so the
        // interleaving order is known.
        adc_set_round_robin(cap_channels > 1 ? ((1u << ADC_CHANNEL_CH1) | (1u << ADC_CHANNEL_CH2))
                                             : 0u);
        // Remember which channel each buffer lane holds.
        cap_lane_channel[0] = (first_input == ADC_CHANNEL_CH2) ? 1 : 0;
        cap_lane_channel[1] = (cap_channels > 1) ? 1 : -1;

        adc_select_input(first_input);
        drain_fifo();

        const uint32_t total = count_per_channel * (uint32_t)cap_channels;
        dma_channel_config c = dma_channel_get_default_config(dma_chan);
        channel_config_set_transfer_data_size(&c, DMA_SIZE_16);
        channel_config_set_read_increment(&c, false);
        channel_config_set_write_increment(&c, true);
        channel_config_set_dreq(&c, DREQ_ADC);
        dma_channel_configure(dma_chan, &c, cap_buf, &adc_hw->fifo, total, false);
    } else {
        // Digital only: the ADC is not involved and the PIO sets the sample rate.
        cap_channels = 1;
        cap_lane_channel[0] = 0;
        cap_lane_channel[1] = -1;
        actual_rate = rate_per_channel_hz;
    }

    cap_has_dig = with_digital && dma_dig >= 0 && logic_ready;
    if (cap_has_dig) {
        // One IN instruction samples the four inputs.  Its delay field adds cycles: 32
        // cycles per sample give a fine clock divider at slow rates, 4 cycles let the
        // PIO run at up to a quarter of the system clock for digital-only captures.
        const uint32_t sys = clock_get_hz(clk_sys);
        const uint32_t cycles = (actual_rate > 500000u) ? 4u : 32u;
        logic_pio->instr_mem[logic_off] =
            (uint16_t)(pio_encode_in(pio_pins, LOGIC_INPUTS) | ((cycles - 1u) << 8));

        float div = (float)sys / ((float)actual_rate * (float)cycles);
        if (div < 1.0f) div = 1.0f;
        uint32_t dint = (uint32_t)div;
        uint32_t dfrac = (uint32_t)((div - (float)dint) * 256.0f + 0.5f);
        if (dfrac >= 256u) { dint += 1u; dfrac = 0u; }
        if (dint < 1u) { dint = 1u; dfrac = 0u; }

        pio_sm_set_enabled(logic_pio, logic_sm, false);
        pio_sm_clear_fifos(logic_pio, logic_sm);
        pio_sm_restart(logic_pio, logic_sm);
        pio_sm_set_clkdiv_int_frac8(logic_pio, logic_sm, dint, (uint8_t)dfrac);

        // With no ADC running, the rate is whatever the divider produces.
        if (!with_analogue) {
            actual_rate = (uint32_t)((double)sys / ((double)cycles *
                                  ((double)dint + (double)dfrac / 256.0)));
        }

        dma_channel_config dc = dma_channel_get_default_config(dma_dig);
        channel_config_set_transfer_data_size(&dc, DMA_SIZE_16);
        channel_config_set_read_increment(&dc, false);
        channel_config_set_write_increment(&dc, true);
        channel_config_set_dreq(&dc, pio_get_dreq(logic_pio, logic_sm, false));
        dma_channel_configure(dma_dig, &dc, cap_dig, &logic_pio->rxf[logic_sm],
                              count_per_channel, false);
    }

    if (with_analogue) {
        adc_run(true);
        dma_channel_start(dma_chan);
    }
    if (cap_has_dig) {
        dma_channel_start(dma_dig);
        pio_sm_set_enabled(logic_pio, logic_sm, true);
    }
    pending_samples = count_per_channel;
    started_ms = millis();
    running = true;
}

bool capture_done(void)
{
    if (!running) return false;
    if (dma_channel_is_busy(dma_chan)) return false;

    if (cap_has_dig && dma_channel_is_busy(dma_dig)) {
        // The digital capture runs at the same rate, so it should finish at the same
        // moment.  If it does not, something is wrong with the pacing: give up on the
        // digital data rather than freezing the display for ever.
        const uint32_t expected_ms =
            actual_rate ? (uint32_t)((uint64_t)pending_samples * 1000 / actual_rate) : 0;
        if (millis() - started_ms < expected_ms + 100) return false;
        dma_channel_abort(dma_dig);
        cap_has_dig = false;
    }
    if (logic_ready) pio_sm_set_enabled(logic_pio, logic_sm, false);
    adc_run(false);
    running = false;
    return true;
}

void capture_wait(void)
{
    if (!running) return;
    dma_channel_wait_for_finish_blocking(dma_chan);
    if (cap_has_dig) dma_channel_wait_for_finish_blocking(dma_dig);
    adc_run(false);
    running = false;
}
