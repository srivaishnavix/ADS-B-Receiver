/* main.c
 *
 * Production ADS-B receiver firmware for STM32F446RE.
 *
 * Signal path:
 *   1090 MHz antenna -> AD8313 log detector -> TLV3501 comparator -> PA8
 *   PA8 = TIM1_CH1 input capture (rising edges, DMA to circular buffer)
 *   Foreground: scan timestamps -> decode PPM -> CRC-24 check -> UART2 output
 *
 * UART2 (PA2, 115200 8N1) is routed to the ST-LINK Virtual COM Port on
 * Nucleo-64 boards via solder bridges SB13/SB14 (factory default closed).
 *
 * Build:  mingw32-make
 * Flash:  STM32CubeProgrammer or OpenOCD with build/adsb_receiver.bin
 */

#include "rcc_clock.h"
#include "timer_capture.h"
#include "dma_capture.h"
#include "adsb_decoder.h"
#include "uart_debug.h"
#include <stdint.h>

/* Stubs required by startup — this is freestanding firmware. */
void SystemInit(void) {}

int main(void) {
    /* --- Clock: 180 MHz from HSI via PLL --- */
    clock_setup_pll();

    /* --- UART2 at 115200 baud (APB1 = 45 MHz) --- */
    uart2_init_pll();
    uart2_send_string("\r\n====================================\r\n");
    uart2_send_string(" STM32 ADS-B Receiver (production)\r\n");
    uart2_send_string("====================================\r\n");
    uart2_send_string("180 MHz PLL, TIM1 @ 18 MHz, DMA capture.\r\n");
    uart2_send_string("Capturing rising edges on PA8.\r\n\r\n");

    /* --- TIM1 DMA input capture on PA8 --- */
    tim1_init_capture();
    adsb_decoder_reset();

    /* Status report interval: approximate 1-second at 180 MHz.
     * Simple busy-wait counter (no SysTick needed). */
    uint32_t status_interval = 0;

    while (1) {
        /* --- Process captured timestamps --- */
        uint32_t avail = capture_available();

        if (avail > 0) {
            /* Build a linear array of timestamps to process.
             * Handle circular buffer wraparound by processing in
             * up to two segments. */
            uint32_t rp = capture_read_pos;
            uint32_t wp = capture_write_pos();

            if (wp > rp) {
                /* Single contiguous segment */
                uint32_t consumed = 0;
                adsb_decode_buffer(&capture_buf[rp], wp - rp, &consumed);
                capture_read_pos = (rp + consumed) & (CAPTURE_BUF_SIZE - 1);
            } else if (wp < rp) {
                /* Two segments: rp..end, then 0..wp */
                uint32_t seg1_len = CAPTURE_BUF_SIZE - rp;
                uint32_t consumed1 = 0;
                adsb_decode_buffer(&capture_buf[rp], seg1_len, &consumed1);
                capture_read_pos = (rp + consumed1) & (CAPTURE_BUF_SIZE - 1);

                /* Process second segment if first was fully consumed */
                if (consumed1 == seg1_len && wp > 0) {
                    uint32_t consumed2 = 0;
                    adsb_decode_buffer(&capture_buf[0], wp, &consumed2);
                    capture_read_pos = consumed2 & (CAPTURE_BUF_SIZE - 1);
                }
            }
        }

        /* --- Dequeue and print CRC-valid frames --- */
        adsb_frame_t frame;
        while (adsb_dequeue_frame(&frame) == 0) {
            if (adsb_crc24_check(frame.payload)) {
                adsb_stat_crc_pass++;
                uart2_send_string("[ADS-B] ");
                for (int i = 0; i < ADSB_FRAME_BYTES; i++) {
                    uart2_send_hex_byte(frame.payload[i]);
                }
                uart2_send_string("\r\n");
            } else {
                adsb_stat_crc_fail++;
            }
        }

        /* --- Periodic status report (~1 second) --- */
        status_interval++;
        if (status_interval >= 3000000) {
            status_interval = 0;

            uart2_send_string("[STAT] Edges:");
            uart2_send_uint(adsb_stat_edges);
            uart2_send_string(" Preambles:");
            uart2_send_uint(adsb_stat_preambles);
            uart2_send_string(" TimReject:");
            uart2_send_uint(adsb_stat_timing_rejects);
            uart2_send_string(" CRC_OK:");
            uart2_send_uint(adsb_stat_crc_pass);
            uart2_send_string(" CRC_Fail:");
            uart2_send_uint(adsb_stat_crc_fail);
            uart2_send_string(" DMA_Err:");
            uart2_send_uint(dma_overrun_count);
            uart2_send_string("\r\n");
        }
    }
}
