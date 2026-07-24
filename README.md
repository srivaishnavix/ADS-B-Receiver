# DIY ADS-B (1090 MHz Mode S) Receiver — STM32F446RE

Bare-metal firmware for decoding 112-bit ADS-B extended squitter (DF17/DF18)
frames from a custom RF front-end.

## Signal Path

```
1090 MHz Antenna
      │
      ▼
 AD8313 Log Detector  (RF envelope → analog voltage)
      │
      ▼
 TLV3501 Comparator   (analog → digital: HIGH when pulse present)
      │
      ▼
 PA8 / TIM1_CH1        (input capture via DMA at 18 MHz / 55.6 ns)
      │
      ▼
 STM32F446RE           (PPM decode → CRC-24 check → UART output)
      │
      ▼
 PA2 / USART2_TX       (115200 8N1 → ST-LINK Virtual COM Port)
```

## Hardware

| Component | Details |
|-----------|---------|
| MCU | STM32F446RE (Nucleo-64 board assumed) |
| RF Detector | AD8313 Logarithmic Detector Module |
| Comparator | TLV3501AID (rail-to-rail, single channel, SOIC-8) |
| Antenna | 1090 MHz, 69 cm coaxial cable |
| Debug/Flash | On-board ST-LINK/V2-1 via USB |

### Wiring

| Signal | Pin | Function |
|--------|-----|----------|
| Comparator output | PA8 | TIM1_CH1 input capture (AF1) |
| UART TX | PA2 | USART2_TX (AF7), routed to ST-LINK VCP |
| Power | 3.3V / GND | From Nucleo board regulator |

> **Board assumption**: On Nucleo-64 boards, PA2 (USART2_TX) is connected to
> the ST-LINK Virtual COM Port via solder bridges SB13/SB14 (factory default:
> closed).  If using a custom board, connect PA2 to your own USB-UART adapter.

## Toolchain Setup

### Required Tools

1. **ARM GNU Toolchain** (≥12.x):
   - Download from [Arm Developer](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads)
   - Choose the Windows (mingw-w64-i686) hosted, AArch32 bare-metal target (`arm-none-eabi`)
   - Add the `bin/` directory to your system PATH

2. **GNU Make** (`mingw32-make`):
   - Included with MSYS2 (`pacman -S mingw-w64-x86_64-make`) or MinGW
   - Or install via [GnuWin32](http://gnuwin32.sourceforge.net/packages/make.htm)

3. **Native GCC** (for unit tests):
   - Included with MSYS2 (`pacman -S mingw-w64-x86_64-gcc`)

4. **Flashing** (one of):
   - [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html)
   - [OpenOCD](https://openocd.org/) with ST-LINK support

### Verify Installation

```cmd
arm-none-eabi-gcc --version
mingw32-make --version
gcc --version
```

## Build

### Production Firmware (ADS-B decoding)

```cmd
mingw32-make clean
mingw32-make
```

Produces:
- `build/adsb_receiver.elf` — debug ELF
- `build/adsb_receiver.bin` — flash binary
- `build/adsb_receiver.map` — linker map

### Diagnostic Firmware (Stage 1 bring-up)

```cmd
mingw32-make clean
mingw32-make DIAGNOSTIC=1
```

Diagnostic-only firmware that verifies UART output, PA8 signal detection,
and basic timer operation **without** ADS-B decoding.

### Unit Tests

```cmd
mingw32-make test
```

Runs 7 host-side tests:
1. CRC-24 pass on known-valid frame (`8D4840D6202CC371C32CE0576098`)
2. CRC-24 fail on one-bit-corrupted frame
3. Decode ideal timestamps → correct frame
4. Decode with ±2 tick jitter → correct frame
5. Timer wraparound (start near 0xFFF0) → correct frame
6. Missing edge → frame rejected, no crash
7. Extra noise edge → decoder resynchronises

## Flash

### Using STM32CubeProgrammer

```cmd
STM32_Programmer_CLI -c port=SWD -d build/adsb_receiver.bin 0x08000000 -rst
```

### Using OpenOCD

```cmd
openocd -f interface/stlink.cfg -f target/stm32f4x.cfg \
    -c "program build/adsb_receiver.bin 0x08000000 verify reset exit"
```

## Serial Output

Connect a serial terminal (PuTTY, Tera Term, or `screen`) to the ST-LINK
Virtual COM Port at **115200 baud, 8N1**.

### Production Mode Output

```
====================================
 STM32 ADS-B Receiver (production)
====================================
180 MHz PLL, TIM1 @ 18 MHz, DMA capture.
Capturing rising edges on PA8.

[ADS-B] 8D4840D6202CC371C32CE0576098
[STAT] Edges:15230 Preambles:42 TimReject:38 CRC_OK:3 CRC_Fail:1 DMA_Err:0
```

### Diagnostic Mode Output

```
====================================
 STM32 ADS-B: Stage 1 Diagnostic
====================================
UART OK. Watching comparator output on PA8.
Probe PA8 with scope before trusting edge data.
[DIAG] Edges:0 LastGapUs:0 MinGapUs:65535 MaxGapUs:0 | PA8:LOW TIM1:1234
```

## Diagnostic Workflow

| Observation | Meaning | Action |
|-------------|---------|--------|
| Zero edges | Wiring / power / front-end problem | Check comparator power, antenna, coax connections |
| Edges but MinGapUs never below ~10 µs | Comparator/signal-quality issue | Adjust comparator threshold; verify AD8313 output with scope |
| Sub-microsecond gaps visible | Signal present, pulses detected | Good — switch to production firmware |
| PA8 always HIGH | Comparator threshold too low or stuck | Raise threshold voltage or check comparator wiring |
| PA8 always LOW | No signal or comparator not powered | Verify AD8313 output, comparator VCC, threshold |
| Preambles detected, all CRC fail | Decoder timing/polarity issue | Probe PA8 with logic analyser; check `CAPTURE_RISING_EDGE` in `timer_capture.h` |
| CRC passes but garbage callsigns | Bit inversion from wrong polarity | Toggle `CAPTURE_RISING_EDGE` |

> **Hardware validation**: Before claiming live ADS-B reception, probe PA8
> with an oscilloscope or logic analyser to confirm:
> 1. Clean 0–3.3 V digital signal (not analog residue).
> 2. Pulse widths of ~0.5 µs and inter-pulse gaps matching ADS-B timing.
> 3. Frames occurring at aircraft-transmission rates (~1–6 per second per aircraft).

## Clock Configuration

### Production (180 MHz PLL from HSI)

| Parameter | Value | Notes |
|-----------|-------|-------|
| HSI | 16 MHz | Internal oscillator, no crystal needed |
| PLL M÷N÷P | 8 / 180 / 2 | SYSCLK = 180 MHz |
| APB2 | ÷2 = 90 MHz | TIM1 clock = 180 MHz (×2 multiplier) |
| APB1 | ÷4 = 45 MHz | USART2 clock = 45 MHz |
| TIM1 PSC | 9 | Timer tick = 18 MHz (55.6 ns) |
| Flash | 5 wait states | Required at 180 MHz / 3.3 V |

### Diagnostic (16 MHz HSI only)

| Parameter | Value |
|-----------|-------|
| SYSCLK | 16 MHz HSI |
| All prescalers | ÷1 |
| TIM1 PSC | 15 (1 µs ticks) |

## DMA Mapping

TIM1_CH1 input capture → **DMA2, Stream 1, Channel 6** (per RM0390 Table 28).

Circular buffer of 512 × uint16_t. Foreground polls DMA NDTR for new data.
Transfer-error ISR increments overrun counter.

## Limitations

- **56-bit Mode S short squitter** (DF11 etc.) is intentionally unsupported.
  Only 112-bit DF17/DF18 extended squitter is decoded.
- **No live aircraft reception has been verified** — the ARM cross-compiler
  (`arm-none-eabi-gcc`) is not currently installed on this development machine.
  CRC and decoder correctness are verified by host-side unit tests only.
- **Comparator polarity assumed active-HIGH**. If the TLV3501 is wired
  active-LOW, set `CAPTURE_RISING_EDGE` to 0 in `inc/timer_capture.h`.
- **No error correction** — single-bit CRC failures are detected but not
  corrected (Mode S CRC can theoretically correct 1-bit errors).

## Project Structure

```
ADS-B-Receiver/
├── Makefile                  # Build system
├── linker_script.ld          # STM32F446RE memory layout
├── startup_stm32f446xx.s     # Cortex-M4 vector table + Reset_Handler
├── inc/
│   ├── rcc_clock.h           # Clock configuration API
│   ├── timer_capture.h       # TIM1 capture API (diagnostic + DMA)
│   ├── dma_capture.h         # DMA2 Stream 1 driver
│   ├── adsb_decoder.h        # PPM decoder, CRC-24, frame queue
│   └── uart_debug.h          # UART2 transmitter
├── src/
│   ├── main.c                # Production main (DMA + decode loop)
│   ├── main_diag.c           # Stage 1 diagnostic main
│   ├── rcc_clock.c           # HSI and PLL clock setup
│   ├── timer_capture.c       # TIM1 config (diagnostic ISR + DMA mode)
│   ├── dma_capture.c         # DMA2 Stream 1 Channel 6 driver
│   ├── adsb_decoder.c        # PPM decode + CRC-24
│   └── uart_debug.c          # UART2 TX driver
├── tests/
│   └── test_adsb.c           # Host-runnable unit tests
├── build/                    # Build output (gitignored)
└── README.md                 # This file
```
