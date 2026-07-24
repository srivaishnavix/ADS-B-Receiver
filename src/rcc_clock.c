/* rcc_clock.c
 *
 * Clock configuration for STM32F446RE.
 *
 * Provides two modes:
 *   clock_setup_hsi() — 16 MHz from internal HSI.  For Stage 1 diagnostics.
 *   clock_setup_pll() — 180 MHz from HSI-fed PLL.  For production ADS-B decode.
 *
 * The STM32F446 requires PWR overdrive mode for 180 MHz operation.
 */

#include "rcc_clock.h"

/* ---------- Register definitions ---------- */

#define RCC_BASE     0x40023800U
#define RCC_CR       (*(volatile uint32_t *)(RCC_BASE + 0x00U))
#define RCC_PLLCFGR  (*(volatile uint32_t *)(RCC_BASE + 0x04U))
#define RCC_CFGR     (*(volatile uint32_t *)(RCC_BASE + 0x08U))
#define RCC_APB1ENR  (*(volatile uint32_t *)(RCC_BASE + 0x40U))

#define PWR_BASE     0x40007000U
#define PWR_CR       (*(volatile uint32_t *)(PWR_BASE + 0x00U))
#define PWR_CSR      (*(volatile uint32_t *)(PWR_BASE + 0x04U))

#define FLASH_BASE   0x40023C00U
#define FLASH_ACR    (*(volatile uint32_t *)(FLASH_BASE + 0x00U))

/* ---------- HSI-only mode (16 MHz, diagnostic) ---------- */

void clock_setup_hsi(void) {
    /* Ensure HSI is on and ready (normally already running after reset). */
    RCC_CR |= (1U << 0);                  /* HSION */
    while ((RCC_CR & (1U << 1)) == 0) {}  /* Wait HSIRDY */

    /* Select HSI as SYSCLK; clear AHB, APB1, APB2 prescalers (all /1). */
    RCC_CFGR &= ~((3U << 0) | (0xFU << 4) | (7U << 10) | (7U << 13));
    while ((RCC_CFGR & (3U << 2)) != 0) {} /* Wait SWS = HSI */
}

/* ---------- PLL mode (180 MHz from HSI, production) ---------- */

void clock_setup_pll(void) {
    /* --- Step 1: Ensure HSI is running --- */
    RCC_CR |= (1U << 0);                  /* HSION */
    while ((RCC_CR & (1U << 1)) == 0) {}  /* Wait HSIRDY */

    /* --- Step 2: Enable PWR clock and set voltage regulator scale 1 --- */
    RCC_APB1ENR |= (1U << 28);            /* PWREN */
    PWR_CR |= (3U << 14);                 /* VOS = Scale 1 (11) */

    /* --- Step 3: Configure FLASH latency for 180 MHz at 3.3V --- */
    FLASH_ACR = (5U << 0)                 /* LATENCY = 5 wait states */
              | (1U << 8)                 /* PRFTEN  = prefetch enable */
              | (1U << 9)                 /* ICEN    = instruction cache */
              | (1U << 10);               /* DCEN    = data cache */

    /* --- Step 4: Configure bus prescalers ---
     *  AHB  = /1  => HCLK = 180 MHz
     *  APB2 = /2  => 90 MHz periph; timer multiplier x2 => TIM1 clk = 180 MHz
     *  APB1 = /4  => 45 MHz periph; USART2 clk = 45 MHz
     */
    uint32_t cfgr = RCC_CFGR;
    cfgr &= ~((0xFU << 4) | (7U << 10) | (7U << 13));
    cfgr |= (0U << 4)                    /* HPRE  = /1  (0xxx) */
          |  (5U << 10)                   /* PPRE1 = /4  (101)  */
          |  (4U << 13);                  /* PPRE2 = /2  (100)  */
    RCC_CFGR = cfgr;

    /* --- Step 5: Configure PLL ---
     *  Source  = HSI (bit 22 = 0)
     *  PLLM   = 8
     *  PLLN   = 180
     *  PLLP   = 2  (bits 17:16 = 00)
     *  PLLQ   = 4  (not critical, but must be >=2)
     *
     *  VCO_in  = 16 MHz / 8 = 2 MHz   (must be 1-2 MHz)
     *  VCO_out = 2 MHz * 180 = 360 MHz (must be 100-432 MHz)
     *  SYSCLK  = 360 / 2 = 180 MHz
     */
    RCC_CR &= ~(1U << 24);               /* PLL OFF while reconfiguring */
    while ((RCC_CR & (1U << 25)) != 0) {} /* Wait PLL unlocked */

    RCC_PLLCFGR = (8U   << 0)            /* PLLM = 8  */
                | (180U << 6)             /* PLLN = 180 */
                | (0U   << 16)            /* PLLP = /2  (00) */
                | (0U   << 22)            /* PLLSRC = HSI */
                | (4U   << 24);           /* PLLQ = 4  */

    RCC_CR |= (1U << 24);                /* PLL ON */
    while ((RCC_CR & (1U << 25)) == 0) {} /* Wait PLLRDY */

    /* --- Step 6: Enable PWR overdrive for 180 MHz --- */
    PWR_CR |= (1U << 16);                /* ODEN */
    while ((PWR_CSR & (1U << 16)) == 0) {} /* Wait ODRDY */
    PWR_CR |= (1U << 17);                /* ODSWEN */
    while ((PWR_CSR & (1U << 17)) == 0) {} /* Wait ODSWRDY */

    /* --- Step 7: Switch SYSCLK to PLL --- */
    cfgr = RCC_CFGR;
    cfgr &= ~(3U << 0);
    cfgr |= (2U << 0);                   /* SW = PLL */
    RCC_CFGR = cfgr;
    while (((RCC_CFGR >> 2) & 3U) != 2U) {} /* Wait SWS = PLL */
}
