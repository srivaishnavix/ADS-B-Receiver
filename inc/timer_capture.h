#ifndef TIMER_CAPTURE_H
#define TIMER_CAPTURE_H

#include <stdint.h>

/*
 * TIM1 input capture on PA8 (TIM1_CH1, AF1).
 *
 * Two modes:
 *
 * 1. Diagnostic (ISR-based, 1 us resolution):
 *    tim1_init_diag() — PSC=15 at 16 MHz HSI => 1 us per tick.
 *    Updates edge count and gap statistics via per-edge interrupt.
 *    Sufficient for verifying the front-end but too slow for ADS-B.
 *
 * 2. Production (DMA-based, 55.6 ns resolution):
 *    tim1_init_capture() — PSC=9 at 180 MHz timer clock => 18 MHz (55.6 ns).
 *    Captures rising edges into a circular DMA buffer.
 *    No per-edge ISR — the DMA hardware transfers CCR1 to memory.
 */

/* --- Diagnostic mode (Stage 1) --- */

void tim1_init_diag(void);

extern volatile uint32_t tim1_diag_edge_count;
extern volatile uint32_t tim1_diag_last_gap;
extern volatile uint32_t tim1_diag_min_gap;
extern volatile uint32_t tim1_diag_max_gap;

/* --- Production mode (DMA capture) --- */

/*
 * Capture buffer size.  Must be a power of 2 for efficient wraparound.
 * 512 entries at 18 MHz can hold ~28 us of edge data at the maximum
 * ADS-B edge rate (~224 edges per 120 us frame).
 */
#define CAPTURE_BUF_SIZE  512U

void tim1_init_capture(void);

/*
 * The DMA writes captured CCR1 values (uint16_t) into this circular buffer.
 * Foreground code reads from capture_read_pos up to the DMA write position
 * (derived from DMA NDTR register).
 */
extern volatile uint16_t capture_buf[CAPTURE_BUF_SIZE];
extern volatile uint32_t capture_read_pos;

/* Returns the current DMA write position (0..CAPTURE_BUF_SIZE-1). */
uint32_t capture_write_pos(void);

/* Returns number of unread entries available. */
uint32_t capture_available(void);

/*
 * Comparator polarity.  If the TLV3501 output is active-HIGH (pulse present
 * = HIGH), capture rising edges.  If inverted, change to 0.
 */
#define CAPTURE_RISING_EDGE  1

#endif /* TIMER_CAPTURE_H */
