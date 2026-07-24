#ifndef RCC_CLOCK_H
#define RCC_CLOCK_H

#include <stdint.h>

/*
 * Clock configuration for STM32F446RE ADS-B receiver.
 *
 * Two configurations are provided:
 *
 * 1. HSI-only (diagnostic): 16 MHz SYSCLK from internal oscillator.
 *    Simple and reliable for verifying UART and GPIO before enabling PLL.
 *
 * 2. PLL (production): 180 MHz SYSCLK from HSI via PLL.
 *    Required for the 18 MHz TIM1 capture clock used by ADS-B decoding.
 *
 * Clock tree (production):
 *   HSI 16 MHz -> /M=8 -> 2 MHz VCO input -> *N=180 -> 360 MHz VCO
 *   VCO 360 MHz -> /P=2 -> SYSCLK 180 MHz
 *   SYSCLK -> AHB /1 -> HCLK 180 MHz
 *   HCLK -> APB2 /2 -> 90 MHz periph, TIM1 clock = 180 MHz (x2 multiplier)
 *   HCLK -> APB1 /4 -> 45 MHz periph, USART2 clock = 45 MHz
 */

/* Production timing constants (180 MHz PLL mode) */
#define SYSCLK_HZ       180000000U
#define APB2_TIMER_HZ   180000000U   /* TIM1 clock (APB2 prescaler != 1 => x2) */
#define APB1_PERIPH_HZ   45000000U   /* USART2 clock */

/* TIM1 prescaler: 180 MHz / (9+1) = 18 MHz capture clock */
#define TIM1_PSC_PROD    9U
#define TIM1_TICK_HZ     18000000U   /* 55.6 ns per tick */

/* Diagnostic timing constants (16 MHz HSI mode) */
#define HSI_HZ           16000000U

void clock_setup_hsi(void);   /* 16 MHz HSI, no PLL — for diagnostics */
void clock_setup_pll(void);   /* 180 MHz from HSI via PLL — for production */

#endif /* RCC_CLOCK_H */
