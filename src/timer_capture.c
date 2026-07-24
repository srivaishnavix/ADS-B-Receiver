/* timer_capture.c
 *
 * TIM1 input capture on PA8 / TIM1_CH1.
 *
 * Provides two modes:
 *   - Diagnostic (ISR-based, 1 us ticks) for Stage 1 bring-up.
 *   - Production (DMA-based, 18 MHz = 55.6 ns ticks) for ADS-B decoding.
 *
 * DMA mapping (RM0390, Table 28):
 *   TIM1_CH1 => DMA2, Stream 1, Channel 6
 */

#include "timer_capture.h"
#include "rcc_clock.h"
#include "dma_capture.h"

/* ---------- Peripheral register definitions ---------- */

#define RCC_BASE      0x40023800U
#define RCC_AHB1ENR   (*(volatile uint32_t *)(RCC_BASE + 0x30U))
#define RCC_APB2ENR   (*(volatile uint32_t *)(RCC_BASE + 0x44U))

#define GPIOA_BASE    0x40020000U
#define GPIOA_MODER   (*(volatile uint32_t *)(GPIOA_BASE + 0x00U))
#define GPIOA_AFRH    (*(volatile uint32_t *)(GPIOA_BASE + 0x24U))

#define TIM1_BASE     0x40010000U
#define TIM1_CR1      (*(volatile uint32_t *)(TIM1_BASE + 0x00U))
#define TIM1_DIER     (*(volatile uint32_t *)(TIM1_BASE + 0x0CU))
#define TIM1_SR       (*(volatile uint32_t *)(TIM1_BASE + 0x10U))
#define TIM1_CCMR1    (*(volatile uint32_t *)(TIM1_BASE + 0x18U))
#define TIM1_CCER     (*(volatile uint32_t *)(TIM1_BASE + 0x20U))
#define TIM1_PSC      (*(volatile uint32_t *)(TIM1_BASE + 0x28U))
#define TIM1_ARR      (*(volatile uint32_t *)(TIM1_BASE + 0x2CU))
#define TIM1_CCR1     (*(volatile uint32_t *)(TIM1_BASE + 0x34U))

#define NVIC_ISER0    (*(volatile uint32_t *)(0xE000E100U))

/* ---------- Diagnostic mode globals ---------- */

volatile uint32_t tim1_diag_edge_count = 0;
volatile uint32_t tim1_diag_last_gap   = 0;
volatile uint32_t tim1_diag_min_gap    = 0xFFFF;
volatile uint32_t tim1_diag_max_gap    = 0;

static uint16_t diag_prev_capture = 0;
static uint32_t diag_have_prev    = 0;

/* ---------- Common GPIO setup ---------- */

static void pa8_af1_init(void) {
    RCC_AHB1ENR |= (1U << 0);   /* GPIOA clock */
    RCC_APB2ENR |= (1U << 0);   /* TIM1 clock */

    /* PA8 -> Alternate Function mode */
    GPIOA_MODER &= ~(3U << 16);
    GPIOA_MODER |=  (2U << 16);
    /* PA8 AF1 = TIM1_CH1 */
    GPIOA_AFRH  &= ~(0xFU << 0);
    GPIOA_AFRH  |=  (1U << 0);
}

/* ====================================================================
 * DIAGNOSTIC MODE — ISR-based, 1 us resolution at 16 MHz HSI
 * ==================================================================== */

void tim1_init_diag(void) {
    pa8_af1_init();

    /* 16 MHz / (15+1) = 1 MHz => 1 us per tick */
    TIM1_PSC  = 15;
    TIM1_ARR  = 0xFFFF;

    /* CC1 mapped to TI1 (direct), no filter */
    TIM1_CCMR1 = (1U << 0);

    /* Capture both edges for diagnostic (rising + falling) */
    TIM1_CCER = (1U << 0)       /* CC1E  = capture enable */
              | (1U << 1)       /* CC1P  = falling edge */
              | (1U << 3);      /* CC1NP = + rising => both */

    TIM1_DIER |= (1U << 1);     /* CC1IE = capture interrupt enable */
    NVIC_ISER0 |= (1U << 27);   /* TIM1_CC_IRQn = 27 */
    TIM1_CR1  |= (1U << 0);     /* CEN = start timer */
}

/* Diagnostic ISR: just updates counters, no decoding, no UART. */
void TIM1_CC_IRQHandler(void) {
    if ((TIM1_SR & (1U << 1)) != 0) {
        uint16_t captured = (uint16_t)TIM1_CCR1;
        TIM1_SR = ~(1U << 1);   /* Clear CC1IF (rc_w0) */

        if (diag_have_prev) {
            uint16_t gap = captured - diag_prev_capture;  /* modular 16-bit */
            tim1_diag_last_gap = gap;
            if (gap < tim1_diag_min_gap) tim1_diag_min_gap = gap;
            if (gap > tim1_diag_max_gap) tim1_diag_max_gap = gap;
        }

        diag_prev_capture = captured;
        diag_have_prev = 1;
        tim1_diag_edge_count++;
    }
}

/* ====================================================================
 * PRODUCTION MODE — DMA-based, 18 MHz resolution
 * ==================================================================== */

volatile uint16_t capture_buf[CAPTURE_BUF_SIZE];
volatile uint32_t capture_read_pos = 0;

void tim1_init_capture(void) {
    pa8_af1_init();

    /* 180 MHz TIM1 clock / (9+1) = 18 MHz => 55.6 ns per tick */
    TIM1_PSC = TIM1_PSC_PROD;
    TIM1_ARR = 0xFFFF;

    /* CC1 mapped to TI1 (direct), no filter, no prescaler */
    TIM1_CCMR1 = (1U << 0);

#if CAPTURE_RISING_EDGE
    /* Rising edge only: CC1P=0, CC1NP=0 */
    TIM1_CCER = (1U << 0);      /* CC1E only */
#else
    /* Falling edge only: CC1P=1, CC1NP=0 */
    TIM1_CCER = (1U << 0) | (1U << 1);
#endif

    /* Enable DMA request on CC1 capture event (CC1DE, bit 9) */
    TIM1_DIER |= (1U << 9);

    /* Configure DMA2 Stream 1 Channel 6 for TIM1_CH1 capture */
    dma2_stream1_init((volatile uint16_t *)&TIM1_CCR1,
                      (uint16_t *)capture_buf,
                      CAPTURE_BUF_SIZE);

    /* Start timer */
    TIM1_CR1 |= (1U << 0);
}

uint32_t capture_write_pos(void) {
    return dma2_stream1_write_pos();
}

uint32_t capture_available(void) {
    uint32_t wp = capture_write_pos();
    uint32_t rp = capture_read_pos;
    return (wp - rp) & (CAPTURE_BUF_SIZE - 1);
}
