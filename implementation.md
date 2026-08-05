# Bare-Metal ADS-B Receiver & Decoder Framework

This project is a lightweight, bare-metal C application for capturing, decoding, and streaming 1090 MHz ADS-B aircraft signals on an STM32F446RE microcontroller.

It uses direct register manipulation to measure pulse timing via hardware input capture interrupts, reconstructs raw message bits using Pulse Position Modulation (PPM), validates frame integrity with a 24-bit Cyclic Redundancy Check (CRC), and streams valid frames over UART.

---

## 🛠 Hardware Mapping & System Parameters

* **Signal Input Pin:** `PA8` (Timer 1, Channel 1 - Alternate Function `AF1`)
* **Serial Debug Pin:** `PA2` (TX mapped to USART2, Alternate Function `AF7`, 115200 Baud)
* **Master Clock:** External 8 MHz Crystal (HSE) scaled via PLL to 180 MHz (`SYSCLK`)
* **Timer Clock:** APB2 Timer clock prescaled to 10 MHz (1 tick = 0.1 µs, 16-bit counter `0x0000`–`0xFFFF`)

---

## 📁 System Architecture & Directory Structure

├── Inc/
│   ├── adsb_decoder.h    # Core decoder macros, tracking variables, and function declarations
│   ├── rcc_clock.h       # System clock and bus divider function declarations
│   ├── timer_capture.h   # Timer 1 capture initialization and ISR declarations
│   ├── uart_debug.h      # Register-level serial driver function declarations
│   └── main.h            # Pin assignments and top-level defines
└── Src/
    ├── main.c            # Program entry point and diagnostic loop
    ├── rcc_clock.c       # Clock scaling (180 MHz) and flash latency logic
    ├── timer_capture.c   # GPIO PA8 setup, Timer 1 capture init, and IRQ handler
    ├── uart_debug.c      # USART2 driver and numeric-to-ASCII conversion routines
    ├── adsb_decoder.c    # Signal decoding engine, PPM state machine, and CRC-24 validator
    └── stm32f4xx_it.c    # Cortex-M4 vector table interrupt entry points

---

## ⚙️ Detailed Module Breakdown & Function Reference

### 1. Clock Configuration (`Src/rcc_clock.c`)

Configures the microcontroller's power and clock management tree to scale the CPU clock from the default 16 MHz HSI to 180 MHz using the external 8 MHz crystal oscillator.

---

#### `void clock_setup(void)`
* **Purpose:** Sets flash latency wait states, enables the High-Speed External (HSE) clock, configures PLL multiplication parameters, sets APB prescalers, and switches system execution to the high-speed PLL.
* **Inputs:** None
* **Outputs:** None
* **Register-Level Execution Steps:**
  1. Sets bit 16 (`HSEON`) in `RCC_CR` to start the 8 MHz crystal oscillator.
  2. Polls bit 17 (`HSERDY`) in `RCC_CR` in a loop until the oscillator stabilizes.
  3. Writes `5` to bits `[3:0]` (`LATENCY`) in `FLASH_ACR` to introduce 5 Flash CPU wait states required for 180 MHz execution.
  4. Clears `RCC_PLLCFGR` and sets dividers/multipliers:
     * `PLLM` (Bits 5:0 = 8): $8 \text{ MHz} / 8 = 1 \text{ MHz}$ input clock to VCO.
     * `PLLN` (Bits 14:6 = 360): Multiplies clock to $1 \text{ MHz} \times 360 = 360 \text{ MHz}$ VCO.
     * `PLLP` (Bits 17:16 = 0): Divides VCO by 2 for primary clock ($360 \text{ MHz} / 2 = 180 \text{ MHz}$).
     * `PLLSRC` (Bit 22 = 1): Selects HSE as source for PLL.
     * `PLLQ` (Bits 27:24 = 8): Divides VCO for USB/SDIO domains ($360 \text{ MHz} / 8 = 45 \text{ MHz}$).
  5. Sets bit 24 (`PLLON`) in `RCC_CR` to start the PLL engine, then polls bit 25 (`PLLRDY`) until locked.
  6. Configures peripheral bus prescalers in `RCC_CFGR`:
     * Bits `[12:10]` set to `101` (Divide APB1 by 4 $\rightarrow 180 \text{ MHz} / 4 = 45 \text{ MHz}$).
     * Bits `[15:13]` set to `100` (Divide APB2 by 2 $\rightarrow 180 \text{ MHz} / 2 = 90 \text{ MHz}$).
  7. Sets bits `[1:0]` (`SW`) in `RCC_CFGR` to `10` (binary) to select PLL as SYSCLK, then polls bits `[3:2]` (`SWS`) until hardware confirms the switch.

---

### 2. Timer Input Capture (`Src/timer_capture.c`)

Configures pin `PA8` as an input capture line and configures Timer 1 to timestamp pulse transitions, invoking an interrupt service routine on every edge.

---

#### `void tim1_init(void)`
* **Purpose:** Initializes clock gates for GPIOA and Timer 1, configures `PA8` for Alternate Function `AF1`, sets up Timer 1 for 10 MHz input capture on both edges, and enables CPU interrupts in the NVIC.
* **Inputs:** None
* **Outputs:** None
* **Register-Level Execution Steps:**
  1. Sets bit 0 (`GPIOAEN`) in `RCC_AHB1ENR` and bit 0 (`TIM1EN`) in `RCC_APB2ENR` to supply clock power.
  2. Sets bits `[17:16]` of `GPIOA_MODER` to `10` (Alternate Function) and sets bits `[3:0]` of `GPIOA_AFRH` to `0001` (`AF1` mapping to `TIM1_CH1`).
  3. Writes `17` to `TIM1_PSC` to divide the 180 MHz timer clock down to 10 MHz ($180 / (17 + 1) = 10 \text{ MHz}$, 0.1 µs tick precision).
  4. Writes `0xFFFF` (65,535) to `TIM1_ARR` to define the maximum 16-bit counter limit.
  5. Clears `TIM1_CCMR1` and sets bits `[1:0]` (`CC1S`) to `01` to configure Channel 1 as input tied to `TI1`.
  6. Clears `TIM1_CCER` and sets:
     * Bit 0 (`CC1E` = 1): Enables Capture Channel 1.
     * Bit 1 (`CC1P` = 1) & Bit 3 (`CC1NP` = 1): Enables edge trigger for **both rising and falling edges**.
  7. Sets bit 1 (`CC1IE`) in `TIM1_DIER` to enable Channel 1 Interrupt generation.
  8. Sets bit 27 in `NVIC_ISER0` to enable the Timer 1 Capture Interrupt slot on the ARM Cortex-M4 NVIC.
  9. Sets bit 0 (`CEN`) in `TIM1_CR1` to start the counter.

---

#### `void TIM1_CC_IRQHandler(void)`
* **Purpose:** Hardware Interrupt Handler triggered every time an electrical pulse transition occurs on pin `PA8`. Snapshots the raw counter timestamp and passes it to the decoder.
* **Inputs:** None (Triggered directly by hardware IRQ vector 27)
* **Outputs:** None
* **Register-Level Execution Steps:**
  1. Checks if bit 1 (`CC1IF`) in `TIM1_SR` is set to confirm an edge event occurred on Channel 1.
  2. Reads the captured 16-bit timestamp value from register `TIM1_CCR1` and stores it in global variable `last_captured_time`.
  3. Calls `adsb_process_timestamp(last_captured_time)` in `adsb_decoder.c` to advance signal processing.
  4. Clears bit 1 (`CC1IF`) in `TIM1_SR` by masking to allow subsequent edge triggers.

---

### 3. UART Serial Debug Driver (`Src/uart_debug.c`)

Direct register-level USART driver for streaming text strings, decimal numbers, and raw binary ADS-B payloads formatted as uppercase ASCII hexadecimal over pin `PA2`.

---

#### `void uart2_init(void)`
* **Purpose:** Powers up USART2 and GPIOA peripherals, maps `PA2` as the TX pin, sets the baud rate register for 115200 baud based on a 45 MHz APB1 clock, and enables the transmitter.
* **Inputs:** None
* **Outputs:** None
* **Register-Level Execution Steps:**
  1. Sets bit 0 (`GPIOAEN`) in `RCC_AHB1ENR` and bit 17 (`USART2EN`) in `RCC_APB1ENR` to power hardware blocks.
  2. Writes `10` (binary) to bits `[5:4]` of `GPIOA_MODER` to set `PA2` to Alternate Function mode.
  3. Writes `0111` (`AF7`) to bits `[11:8]` of `GPIOA_AFRL` to route pin `PA2` to `USART2_TX`.
  4. Calculates baud rate divider for 115200 baud on a 45 MHz APB1 bus:
     $$\text{USARTDIV} = \frac{45,000,000}{16 \times 115200} = 24.4140625$$
     * Mantissa: $24 \rightarrow \text{0x18}$
     * Fraction: $0.4140625 \times 16 = 6.625 \approx 7 \rightarrow \text{0x7}$
     * Writes `0x0187` to register `UART2_BRR`.
  5. Writes `0` to `UART2_CR1`, then sets bit 3 (`TE` = Transmitter Enable) and bit 13 (`UE` = USART Enable) to activate serial transmission.

---

#### `void uart2_send_char(char c)`
* **Purpose:** Transmits a single 8-bit ASCII character over the serial line.
* **Inputs:** `c` (*char*) — The ASCII character byte to send.
* **Outputs:** None
* **Register-Level Execution Steps:**
  1. Polls bit 7 (`TXE` = Transmit Data Register Empty) in `UART2_SR` until hardware flags that the transmit holding register is ready.
  2. Writes character `c` directly into data register `UART2_DR` to initiate hardware transmission.

---

#### `void uart2_send_string(char *string)`
* **Purpose:** Transmits a null-terminated string of characters sequentially over UART.
* **Inputs:** `string` (*char pointer*) — Pointer to the null-terminated character array.
* **Outputs:** None
* **Execution Steps:**
  1. Iterates through the memory buffer byte-by-byte.
  2. Passes each character to `uart2_send_char()` until encountering the null terminator (`\0`).

---

#### `void uart2_send_hex_byte(unsigned char byte)`
* **Purpose:** Converts an 8-bit binary value into two uppercase ASCII hexadecimal characters and transmits them via UART (e.g., `0x8D` $\rightarrow$ `"8D"`).
* **Inputs:** `byte` (*unsigned char*) — The raw 8-bit binary value to convert and output.
* **Outputs:** None
* **Execution Steps:**
  1. Extracts the upper nibble using `(byte >> 4) & 0x0F` and looks up the corresponding character in an internal table (`"0123456789ABCDEF"`).
  2. Transmits the upper character using `uart2_send_char()`.
  3. Extracts the lower nibble using `byte & 0x0F` and transmits the second character.

---

#### `void uart2_send_uint(unsigned int val)`
* **Purpose:** Converts a 32-bit unsigned integer into an ASCII decimal representation and transmits it over UART (e.g., `12345` $\rightarrow$ `"12345"`).
* **Inputs:** `val` (*unsigned int*) — The integer value to output.
* **Outputs:** None
* **Execution Steps:**
  1. Checks if `val == 0`; if true, transmits `'0'` immediately and exits.
  2. Uses modulo arithmetic (`val % 10`) to extract decimal digits in reverse order, storing them in a local 11-byte stack buffer.
  3. Loops through the stack buffer backwards, calling `uart2_send_char()` for each digit to ensure correct character ordering.

---

### 4. ADS-B Decoder Core (`Src/adsb_decoder.c`)

Real-time state machine that processes pulse timestamps, identifies 8 µs preamble sync patterns, reconstructs PPM bit payloads, and verifies frames using CRC-24 division.

---

#### `void adsb_process_timestamp(unsigned int current_timestamp)`
* **Purpose:** Master entry point called by the Timer ISR for every captured signal edge. Manages state machine flow, pulse delta calculation, preamble hunting, bit extraction, and CRC execution.
* **Inputs:** `current_timestamp` (*unsigned int*) — The 16-bit tick value from `TIM1_CCR1`.
* **Outputs:** None
* **Execution Steps:**
  1. Increments global counter `edge_count`.
  2. Computes tick interval delta: `delta = (current_timestamp - previous_timestamp) & 0xFFFF`. Masking handles 16-bit timer overflow automatically.
  3. Updates `previous_timestamp = current_timestamp`.
  4. Branches based on `decoder_state`:
     * If `decoder_state == 0`: Passes `delta` to `check_preamble(delta)`.
     * If `decoder_state == 1`: Passes `delta` to `process_ppm_bit(delta)`.

---

#### `int check_preamble(unsigned int delta)`
* **Purpose:** Implements a sliding window search across pulse interval deltas to detect the standard 8 µs ADS-B preamble header (4 pulses).
* **Inputs:** `delta` (*unsigned int*) — Elapsed ticks since last edge transition.
* **Outputs:** `int` — Returns `1` if a valid preamble pattern is matched; `0` otherwise.
* **Timing Limits (10 MHz Clock / 0.1 µs per tick):**
  * Shifts recent deltas through a 3-element array: `delta_history[0]`, `delta_history[1]`, `delta_history[2]`.
  * Checks bounds against expected ADS-B pulse spacing:
    * Gap 1 (`delta_history[0]`): Expected 1.0 µs (10 ticks) $\rightarrow$ Valid Range: `8–12` ticks.
    * Gap 2 (`delta_history[1]`): Expected 2.5 µs (25 ticks) $\rightarrow$ Valid Range: `23–27` ticks.
    * Gap 3 (`delta_history[2]`): Expected 1.2 µs (12 ticks) $\rightarrow$ Valid Range: `10–14` ticks.
  * If all three gaps fall within bounds:
    * Increments `preamble_count`.
    * Clears `bit_counter = 0` and zeroes out the 14-byte `payload` buffer.
    * Sets `decoder_state = 1` and returns `1`.

---

#### `void process_ppm_bit(unsigned int delta)`
* **Purpose:** Decodes Pulse Position Modulated (PPM) data pulses into binary 1s and 0s and packs them into the payload byte array.
* **Inputs:** `delta` (*unsigned int*) — Elapsed ticks since last edge transition.
* **Outputs:** None
* **Logic:**
  * ADS-B sends bits at 1 Mbps (1 µs per bit cell).
  * **Short Delta (4–7 ticks / 0.4–0.7 µs):** Decoded as Logic `1`. Sets the bit at position `bit_counter` inside byte `payload[bit_counter / 8]`.
  * **Long Delta (9–12 ticks / 0.9–1.2 µs):** Decoded as Logic `0`. Leaves target bit as `0`.
  * **Out-of-Bounds Delta:** Timing fault or corrupt pulse. Resets `decoder_state = 0`.
  * Increments `bit_counter`. Upon reaching 112 bits, passes `payload` to `validate_crc24(payload)` and resets `decoder_state = 0`.

---

#### `int validate_crc24(unsigned char *frame)`
* **Purpose:** Performs bitwise modulo-2 checksum division across the 112-bit payload using the standard Mode-S generator polynomial to check frame validity.
* **Inputs:** `frame` (*unsigned char pointer*) — Pointer to 14-byte array containing the reconstructed 112-bit message.
* **Outputs:** `int` — Returns `1` if CRC checksum passes (`0x000000` remainder); `0` if corrupt.
* **Logic:**
  * Generator Polynomial: $P(x) = x^{24} + x^{23} + x^{10} + x^3 + 1$ (`0xFFF409`).
  * Copies 14-byte `frame` into a local work buffer.
  * Shifts bitwise across the first 88 data bits, applying bitwise XOR (`^`) operations against `0xFFF409` whenever the leading bit is `1`.
  * Evaluates the final 24 bits (`frame[11]`, `frame[12]`, `frame[13]`):
    * **Passed:** If remainder is `0x000000`, increments `crc_pass_count`, prints frame using `uart2_send_hex_byte()`, and returns `1`.
    * **Failed:** If remainder is non-zero, increments `crc_fail_count` and returns `0`.

---

### 5. Main Firmware Application (`Src/main.c`)

Serves as program entry point, running sequence initializations and hosting a periodic terminal diagnostic loop.

---

#### `int main(void)`
* **Purpose:** Top-level program entry point. Initializes clock tree, UART, and timer hardware, then enters an infinite loop printing real-time diagnostic metrics over serial every ~3 seconds.
* **Inputs:** None
* **Outputs:** `int` — Returns `0` (never reached in embedded execution).
* **Execution Steps:**
  1. Calls `clock_setup()` to switch core clock execution to 180 MHz.
  2. Runs a stabilizing software spin loop (`100,000` iterations).
  3. Calls `uart2_init()` to set up serial debug streaming at 115200 baud.
  4. Calls `uart2_send_string()` to output system startup banners.
  5. Calls `tim1_init()` to enable input capture on pin `PA8` and start hardware pulse timing.
  6. Enters `while(1)` infinite loop:
     * Executes a delay loop (`90,000,000` iterations $\approx$ 3 seconds at 180 MHz).
     * Reads global counters (`edge_count`, `preamble_count`, `crc_fail_count`, `crc_pass_count`).
     * Reads live register states: `GPIOA_IDR & (1 << 8)` (evaluates whether `PA8` is currently high/low) and `TIM1_CNT` (verifies timer counter is actively ticking).
     * Formats and prints diagnostic metrics over serial:
       ```text
       [STATUS] Edges:12450 Preambles:14 CRC Fail:2 CRC Pass:12 | PA8:LOW TIM1:42105
       ```