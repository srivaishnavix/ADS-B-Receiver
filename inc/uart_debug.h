#ifndef UART_DEBUG_H
#define UART_DEBUG_H

/*
 * Minimal UART2 transmitter for debug/diagnostic output.
 *
 * PA2 = USART2_TX, AF7.  On Nucleo-64 boards this is wired
 * to the ST-LINK Virtual COM Port via solder bridges SB13/SB14
 * (factory default = closed).
 *
 * Two init functions:
 *   uart2_init_hsi() — BRR for 115200 baud at APB1 = 16 MHz (HSI mode).
 *   uart2_init_pll() — BRR for 115200 baud at APB1 = 45 MHz (PLL mode).
 */

void uart2_init_hsi(void);
void uart2_init_pll(void);
void uart2_send_char(char c);
void uart2_send_string(const char *s);
void uart2_send_hex_byte(unsigned char byte);
void uart2_send_uint(unsigned int val);

#endif /* UART_DEBUG_H */
