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
