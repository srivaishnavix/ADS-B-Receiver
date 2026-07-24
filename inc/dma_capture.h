#ifndef DMA_CAPTURE_H
#define DMA_CAPTURE_H

#include <stdint.h>

/*
 * DMA2 Stream 1 Channel 6 — transfers TIM1_CCR1 to a circular buffer.
 *
 * Reference: RM0390 Table 28 (DMA2 request mapping).
 *   TIM1_CH1 => DMA2, Stream 1, Channel 6.
 */

/* Initialise DMA2 Stream 1 for circular half-word transfers.
 * periph: pointer to the TIM1_CCR1 register.
 * mem:    pointer to the destination buffer.
 * count:  number of uint16_t entries in the circular buffer (must be power of 2). */
void dma2_stream1_init(volatile uint16_t *periph,
                       uint16_t *mem,
                       uint32_t count);

/* Returns the current write position (0..count-1) derived from DMA NDTR. */
uint32_t dma2_stream1_write_pos(void);

/* Overrun counter — incremented if a FIFO or transfer error is detected. */
extern volatile uint32_t dma_overrun_count;

#endif /* DMA_CAPTURE_H */
