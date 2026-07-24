/* dma_capture.c
 *
 * DMA2 Stream 1, Channel 6 — TIM1_CH1 input capture to circular buffer.
 *
 * Reference: RM0390 (STM32F446) Table 28, DMA2 request mapping.
 *   TIM1_CH1 => DMA2, Stream 1, Channel 6.
 *
 * The DMA transfers 16-bit CCR1 values into a circular buffer in memory.
 * No per-transfer ISR — the foreground polls the DMA NDTR register to
 * determine how many new entries are available.
 *
 * A lightweight transfer-error ISR increments the overrun counter so the
 * application can detect lost data.
 */

#include "dma_capture.h"

/* ---------- Register definitions ---------- */

#define RCC_BASE       0x40023800U
#define RCC_AHB1ENR    (*(volatile uint32_t *)(RCC_BASE + 0x30U))

/*
 * DMA2 base = 0x40026400
 * Stream 1 offset = 0x18 + 1*0x18 = 0x30  (stream n starts at 0x10 + n*0x18)
 *   Actually: Stream 0 starts at offset 0x10.
 *   Stream n registers start at 0x10 + n * 0x18.
 *   Stream 1: 0x10 + 0x18 = 0x28
 */
#define DMA2_BASE      0x40026400U

/* Low interrupt status register (streams 0-3) */
#define DMA2_LISR      (*(volatile uint32_t *)(DMA2_BASE + 0x00U))
/* Low interrupt flag clear register (streams 0-3) */
#define DMA2_LIFCR     (*(volatile uint32_t *)(DMA2_BASE + 0x08U))

/* Stream 1 registers */
#define DMA2_S1CR      (*(volatile uint32_t *)(DMA2_BASE + 0x28U))
#define DMA2_S1NDTR    (*(volatile uint32_t *)(DMA2_BASE + 0x2CU))
#define DMA2_S1PAR     (*(volatile uint32_t *)(DMA2_BASE + 0x30U))
#define DMA2_S1M0AR    (*(volatile uint32_t *)(DMA2_BASE + 0x34U))
#define DMA2_S1FCR     (*(volatile uint32_t *)(DMA2_BASE + 0x3CU))

/* NVIC */
#define NVIC_ISER1     (*(volatile uint32_t *)(0xE000E104U))
/* DMA2_Stream1 IRQn = 57.  ISER1 bit = 57 - 32 = 25. */
#define DMA2_STREAM1_IRQN_BIT  (1U << 25)

/* LISR / LIFCR bit positions for Stream 1:
 *   TCIF1  = bit 11
 *   HTIF1  = bit 10
 *   TEIF1  = bit 9
 *   DMEIF1 = bit 8
 *   FEIF1  = bit 6
 */
#define DMA_LISR_TEIF1   (1U << 9)
#define DMA_LISR_DMEIF1  (1U << 8)
#define DMA_LISR_FEIF1   (1U << 6)
#define DMA_LIFCR_ALL_S1 (0xFU << 6)  /* Clear all Stream 1 flags (bits 6-11) */

/* ---------- State ---------- */

volatile uint32_t dma_overrun_count = 0;
static uint32_t   buf_size = 0;

/* ---------- Init ---------- */

void dma2_stream1_init(volatile uint16_t *periph,
                       uint16_t *mem,
                       uint32_t count)
{
    buf_size = count;

    /* Enable DMA2 clock */
    RCC_AHB1ENR |= (1U << 22);

    /* Disable stream before configuring */
    DMA2_S1CR &= ~(1U << 0);       /* EN = 0 */
    while (DMA2_S1CR & (1U << 0)) {} /* Wait until disabled */

    /* Clear all pending interrupt flags for Stream 1 */
    DMA2_LIFCR = DMA_LIFCR_ALL_S1;

    /* Peripheral address = TIM1_CCR1 */
    DMA2_S1PAR = (uint32_t)periph;

    /* Memory address = circular buffer */
    DMA2_S1M0AR = (uint32_t)mem;

    /* Number of data items */
    DMA2_S1NDTR = count;

    /*
     * Stream 1 Configuration Register:
     *   CHSEL[27:25] = 6  (channel 6 for TIM1_CH1)
     *   MBURST = 00       (single transfer)
     *   PBURST = 00       (single transfer)
     *   PL     = 11       (very high priority)
     *   MSIZE  = 01       (half-word = 16 bit)
     *   PSIZE  = 01       (half-word = 16 bit)
     *   MINC   = 1        (memory address increment)
     *   PINC   = 0        (peripheral address fixed)
     *   CIRC   = 1        (circular mode)
     *   DIR    = 00       (peripheral to memory)
     *   TEIE   = 1        (transfer error interrupt enable)
     *   EN     = 0        (not enabled yet)
     */
    DMA2_S1CR = (6U << 25)       /* CHSEL = 6 */
              | (3U << 16)       /* PL = very high */
              | (1U << 13)       /* MSIZE = half-word */
              | (1U << 11)       /* PSIZE = half-word */
              | (1U << 10)       /* MINC = 1 */
              | (0U << 9)        /* PINC = 0 */
              | (1U << 8)        /* CIRC = 1 */
              | (0U << 6)        /* DIR = periph-to-mem */
              | (1U << 2);       /* TEIE = transfer error interrupt */

    /* Disable FIFO (use direct mode for lowest latency) */
    DMA2_S1FCR = 0;

    /* Enable transfer error interrupt in NVIC */
    NVIC_ISER1 |= DMA2_STREAM1_IRQN_BIT;

    /* Enable the stream */
    DMA2_S1CR |= (1U << 0);
}

/* ---------- Write position ---------- */

uint32_t dma2_stream1_write_pos(void) {
    /*
     * NDTR counts down from buf_size to 0, then wraps back to buf_size.
     * Write position = buf_size - NDTR.
     * When NDTR == buf_size, write_pos == 0 (beginning of buffer).
     * When NDTR == 1, write_pos == buf_size-1 (last element).
     * When NDTR == 0, write_pos == buf_size, which should be masked.
     */
    uint32_t ndtr = DMA2_S1NDTR;
    uint32_t wp = buf_size - ndtr;
    return wp & (buf_size - 1);  /* Handle NDTR==0 edge case */
}

/* ---------- Error ISR ---------- */

void DMA2_Stream1_IRQHandler(void) {
    uint32_t lisr = DMA2_LISR;

    if (lisr & (DMA_LISR_TEIF1 | DMA_LISR_DMEIF1 | DMA_LISR_FEIF1)) {
        dma_overrun_count++;
    }

    /* Clear all Stream 1 flags */
    DMA2_LIFCR = DMA_LIFCR_ALL_S1;
}
