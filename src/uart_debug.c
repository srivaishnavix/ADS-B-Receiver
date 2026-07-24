/* uart_debug.c
 *
 * Minimal UART2 transmitter for debug/diagnostic output.
 *
 * PA2 = USART2_TX, AF7.
 * On Nucleo-64 STM32F446RE, PA2 is routed to the ST-LINK Virtual COM Port
 * via solder bridges SB13/SB14 (closed by default).  Connect a serial
 * terminal at 115200 baud, 8N1 to the ST-LINK USB port.
 */

#include "uart_debug.h"
#include <stdint.h>

/* ---------- Register definitions ---------- */

#define RCC_BASE     0x40023800U
#define RCC_AHB1ENR  (*(volatile uint32_t *)(RCC_BASE + 0x30U))
#define RCC_APB1ENR  (*(volatile uint32_t *)(RCC_BASE + 0x40U))

#define GPIOA_BASE   0x40020000U
#define GPIOA_MODER  (*(volatile uint32_t *)(GPIOA_BASE + 0x00U))
#define GPIOA_AFRL   (*(volatile uint32_t *)(GPIOA_BASE + 0x20U))

#define UART2_BASE   0x40004400U
#define UART2_SR     (*(volatile uint32_t *)(UART2_BASE + 0x00U))
#define UART2_DR     (*(volatile uint32_t *)(UART2_BASE + 0x04U))
#define UART2_BRR    (*(volatile uint32_t *)(UART2_BASE + 0x08U))
#define UART2_CR1    (*(volatile uint32_t *)(UART2_BASE + 0x0CU))

/* ---------- Common GPIO setup ---------- */

static void uart2_gpio_init(void) {
    RCC_AHB1ENR |= (1U << 0);   /* GPIOA clock enable */
    RCC_APB1ENR |= (1U << 17);  /* USART2 clock enable */

    /* PA2 alternate function mode */
    GPIOA_MODER &= ~(3U << 4);
    GPIOA_MODER |=  (2U << 4);
    /* PA2 AF7 = USART2_TX */
    GPIOA_AFRL &= ~(0xFU << 8);
    GPIOA_AFRL |=  (7U << 8);
}

/* ---------- Init for HSI mode (APB1 = 16 MHz) ---------- */

void uart2_init_hsi(void) {
    uart2_gpio_init();
    /*
     * BRR = APB1_clock / baud = 16,000,000 / 115,200 = 138.89
     * Mantissa = 138 = 0x8A,  Fraction = round(0.89 * 16) = 14 = 0xE
     * BRR = (0x8A << 4) | 0xE = 0x8AE
     *
     * Note: the previous Stage 1 code used 0x008B (integer 139) which
     * is also valid — the USART treats that as mantissa=8, frac=11 giving
     * a slightly different baud.  0x8AE is more precise.
     */
    UART2_BRR = 0x8AE;
    UART2_CR1 = (1U << 3) | (1U << 13);  /* TE | UE */
}

/* ---------- Init for PLL mode (APB1 = 45 MHz) ---------- */

void uart2_init_pll(void) {
    uart2_gpio_init();
    /*
     * BRR = APB1_clock / baud = 45,000,000 / 115,200 = 390.625
     * Mantissa = 390 = 0x186,  Fraction = round(0.625 * 16) = 10 = 0xA
     * BRR = (0x186 << 4) | 0xA = 0x186A
     */
    UART2_BRR = 0x186A;
    UART2_CR1 = (1U << 3) | (1U << 13);  /* TE | UE */
}

/* ---------- Transmit functions ---------- */

void uart2_send_char(char c) {
    while ((UART2_SR & (1U << 7)) == 0) {}  /* Wait TXE */
    UART2_DR = (uint8_t)c;
}

void uart2_send_string(const char *s) {
    while (*s) {
        uart2_send_char(*s++);
    }
}

void uart2_send_hex_byte(unsigned char byte) {
    static const char hex[] = "0123456789ABCDEF";
    uart2_send_char(hex[(byte >> 4) & 0x0F]);
    uart2_send_char(hex[byte & 0x0F]);
}

void uart2_send_uint(unsigned int val) {
    char buf[11];
    int i = 0;

    if (val == 0) {
        uart2_send_char('0');
        return;
    }

    while (val > 0) {
        buf[i++] = '0' + (char)(val % 10);
        val /= 10;
    }

    while (i > 0) {
        uart2_send_char(buf[--i]);
    }
}
