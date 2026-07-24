/* main_diag.c
 *
 * Stage 1 board bring-up diagnostic firmware.
 *
 * Proves that the STM32 starts, UART works, and PA8 receives transitions
 * from the comparator.  ADS-B decoding is intentionally disabled until the
 * incoming waveform has been verified with an oscilloscope or logic analyser.
 *
 * Build with:  mingw32-make DIAGNOSTIC=1
 *
 * Expected serial output (115200 8N1):
 *   [DIAG] Edges:0  LastGapUs:0  MinGapUs:65535  MaxGapUs:0  | PA8:LOW  TIM1:xxxx
 *
 * Troubleshooting:
 *   - Zero edges          = wiring / power / front-end problem.
 *   - Edges but MinGapUs never below ~10 us = comparator/signal-quality issue.
 *   - Sub-microsecond gaps seen = signal present; ready for production build.
 *   - PA8 always HIGH or LOW = check comparator threshold / power.
 */

#include "rcc_clock.h"
#include "timer_capture.h"
#include "uart_debug.h"

/* Read PA8 electrical level and live TIM1 counter for diagnostics. */
#define GPIOA_IDR  (*(volatile unsigned int *)(0x40020000 + 0x10))
#define TIM1_CNT   (*(volatile unsigned int *)(0x40010000 + 0x24))

void SystemInit(void) {}

int main(void) {
    /* Use the STM32's known-good internal 16 MHz clock for diagnostics.
     * This avoids any PLL configuration complexity while we verify basic I/O. */
    clock_setup_hsi();

    uart2_init_hsi();
    uart2_send_string("\r\n====================================\r\n");
    uart2_send_string(" STM32 ADS-B: Stage 1 Diagnostic\r\n");
    uart2_send_string("====================================\r\n");
    uart2_send_string("UART OK. Watching comparator output on PA8.\r\n");
    uart2_send_string("Probe PA8 with scope before trusting edge data.\r\n");

    /* TIM1 counts input transitions on PA8 via per-edge ISR.
     * Resolution is 1 us (PSC=15 at 16 MHz) — sufficient for diagnostics
     * but too coarse for ADS-B decoding (needs <=0.1 us). */
    tim1_init_diag();

    while (1) {
        /* Approximate one-second delay at the 16 MHz diagnostic clock. */
        for (volatile unsigned int d = 0; d < 4000000; d++);

        uart2_send_string("[DIAG] Edges:");
        uart2_send_uint(tim1_diag_edge_count);
        uart2_send_string(" LastGapUs:");
        uart2_send_uint(tim1_diag_last_gap);
        uart2_send_string(" MinGapUs:");
        uart2_send_uint(tim1_diag_min_gap);
        uart2_send_string(" MaxGapUs:");
        uart2_send_uint(tim1_diag_max_gap);
        uart2_send_string(" | PA8:");
        uart2_send_string((GPIOA_IDR & (1 << 8)) ? "HIGH" : "LOW");
        uart2_send_string(" TIM1:");
        uart2_send_uint(TIM1_CNT);
        uart2_send_string("\r\n");
    }
}
