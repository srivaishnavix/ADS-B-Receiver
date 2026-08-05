# DIY Automatic Dependent Surveillance-Broadcast (ADS-B) Receiver

A custom, bare-metal ADS-B receiver built around the **STM32F446RE** microcontroller. This system captures 1090 MHz RF signals broadcast by commercial and general aviation aircraft, converts the pulses using an analog logarithmic detector and high-speed comparator chain, and decodes Mode-S message frames directly on the MCU via low-latency timer captures.

---

## 📌 Project Overview

ADS-B Out signals are transmitted on **1090 MHz** using Pulse Position Modulation (PPM) at a bitrate of 1 Mbps. 

Rather than relying on a traditional Software Defined Radio (SDR) dongle and PC-side host processing, this project implements a dedicated hardware RF receiver front-end that feeds digitized 3.3V pulses directly into an STM32 timer/DMA peripheral pipeline. This enables low-power, standalone, hardware-level pulse timing and frame decoding.


![image](pictures/hardware_pictures.jpeg)


---

## 📁 Project Directory Structure

```text
.
├── Inc/
│   ├── adsb_decoder.h    # Core decoder macros, tracking variables, and state signatures
│   ├── main.h            # Main application pin mappings and system definitions
│   ├── rcc_clock.h       # RCC clock setup interfaces
│   ├── timer_capture.h   # Timer 1 input capture & ISR declarations
│   └── uart_debug.h      # Serial driver declarations and print utility functions
├── Src/
│   ├── adsb_decoder.c    # Signal decoding engine, PPM state machine, and CRC-24 validator
│   ├── main.c            # Primary entry point and diagnostic reporting loop
│   ├── rcc_clock.c       # Core RCC PLL multiplier and flash latency configuration
│   ├── stm32f4xx_it.c    # Interrupt handlers vector mapping
│   ├── timer_capture.c   # GPIO PA8 setup, Timer 1 capture initialization, and ISR handler
│   └── uart_debug.c      # Low-level USART2 driver and formatters (Hex/ASCII/Decimal)
├── STM32F446RETx_FLASH.ld # Linker Script for flash/RAM memory mapping
├── startup_stm32f446xx.s  # Startup assembly code (Vector table & Reset handler)
├── Makefile               # Automated build script for compiling and linking
├── implementation.md      # Detailed register-level driver and function reference
└── README.md              # Top-level project documentation
```

---

## 📖 Deep-Dive Reference (`implementation.md`)

Located in the root directory, [`implementation.md`](./implementation.md) provides an exhaustive register-level breakdown of the entire bare-metal C codebase. It details:

* **Clock Configuration (`rcc_clock.c`):** Exact register writes to configure the 180 MHz SYSCLK via PLL, APB bus dividers, and Flash wait states.
* **Timer Capture Engine (`timer_capture.c`):** Hardware setup for PA8 (AF1), Timer 1 prescalers (0.1 µs tick precision), edge triggers, and the ISR.
* **UART Debug Driver (`uart_debug.c`):** Register-level USART2 initialization, baud rate generation math (115200 baud), and string/hex formatters.
* **ADS-B Decoder Core (`adsb_decoder.c`):** The state machine algorithms for preamble detection, PPM decoding, and 24-bit CRC polynomial evaluation ($x^{24} + x^{23} + x^{10} + x^3 + 1$).
* **Function Reference:** Every single function is documented with its exact purpose, input parameters, return values, and step-by-step register execution flow.

---

## 🛠 Bare-Metal Build Components Explained

Since this project does not use vendor HAL libraries or external IDEs, it relies on three fundamental bare-metal source elements to build the raw flashable binary:

### 1. `Makefile`
* **What it is:** A build automation configuration script executed by the `make` tool.
* **Role in Project:** It specifies the ARM cross-compiler (`arm-none-eabi-gcc`), compiler flags (`-mcpu=cortex-m4 -mthumb`), header directory paths (`-IInc`), and source compilation targets. It converts C files (`.c`) and assembly files (`.s`) into object files (`.o`), links them into an executable (`.elf`), and strips debugging output to generate the raw flashable binary file (`.bin`).

### 2. Linker Script (`STM32F446RETx_FLASH.ld`)
* **What it is:** A memory configuration layout file that instructs the linker where to place compiled code and variables in hardware memory.
* **Role in Project:** 
  * Defines physical address spaces: Flash memory starting at `0x08000000` (512 KB) and SRAM starting at `0x20000000` (128 KB).
  * Maps program code (`.text` section) and read-only constants (`.rodata`) into Flash.
  * Maps initialized variables (`.data`) and uninitialized variables (`.bss`) into SRAM.
  * Locates the initial Stack Pointer (top of RAM) required during CPU boot.

### 3. Startup Assembly Code (`startup_stm32f446xx.s`)
* **What it is:** Low-level ARM Cortex-M assembly code that runs immediately upon power-on before reaching C code execution.
* **Role in Project:**
  * **Vector Table:** Constructs the interrupt vector table at memory location `0x08000000`, setting the Stack Pointer and addresses for hardware exceptions (Reset, HardFault, SysTick) and peripheral interrupts (such as `TIM1_CC_IRQHandler`).
  * **Reset Handler:** The first function run by the CPU upon reset. It copies initialized global variables from Flash to RAM (`.data`), fills uninitialized variables in RAM with zeroes (`.bss`), and then branches execution directly into `main()`.

---

## 🛠 Hardware Setup & Signal Chain

* **1090 MHz Antenna & 69 cm Co-Axial Cable:** Captures incoming 1090 MHz RF signals from nearby aircraft and routes them to the receiver module.
* **AD8313 Logarithmic Detector Module (0.1–2.5 GHz):** Measures incoming RF signal power and converts high-frequency bursts into a proportional analog DC voltage envelope.
* **TLV3501AID High-Speed Comparator (SOIC-8):** Features a fast 4.5 ns propagation delay with rail-to-rail input/output. Digitizes the analog envelope against a reference threshold into clean 3.3V logic pulses.
* **STM32F446RE Microcontroller (ARM Cortex-M4 @ 180 MHz):** Measures digital pulse durations to detect preambles, extract 112-bit Mode-S payloads, verify CRCs, and parse flight metrics.

---

## ⚡ How It Works

1. **RF Front-End:** The antenna captures ambient Mode-S/ADS-B signals and feeds them to the AD8313 detector.
2. **Envelope Detection:** The AD8313 converts raw RF power into an analog voltage envelope representing signal magnitude.
3. **Digitization:** The TLV3501 compares the envelope against a calibrated reference threshold, converting microsecond RF pulses into 3.3V square pulses.
4. **Frame Processing:** The STM32F446RE uses Timer Input Capture and DMA to measure 1 µs pulse intervals, verify the 8 µs preamble structure, extract the 112-bit payload, and parse flight parameters (ICAO address, altitude, position, velocity).

---

## 🚀 Getting Started

### 1. Clone the Repository

```bash
git clone [https://github.com/Srindot/ADS-B_Receiver_Mode-S.git](https://github.com/Srindot/ADS-B_Receiver_Mode-S.git)
cd ADS-B_Receiver_Mode-S
```

### 2. Environment Setup & Dependencies

Select your operating system environment below to install the necessary toolchain (`arm-none-eabi-gcc`, `make`/`cmake`, and `stlink` utilities).

#### Option A: Ubuntu Native (20.04 / 22.04 / 24.04)

Install the GNU ARM Embedded toolchain and ST-Link flashing utility directly via `apt`:

```bash
sudo apt update
sudo apt install -y build-essential gcc-arm-none-eabi binutils-arm-none-eabi stlink-tools
```

#### Option B: Ubuntu under WSL (Windows Subsystem for Linux)

1. Install the toolchain inside Ubuntu WSL:

    ```bash
    sudo apt update
    sudo apt install -y build-essential gcc-arm-none-eabi binutils-arm-none-eabi stlink-tools usbutils
    ```

2. Proceed to the **USB Passthrough (WSL Setup)** section below to pass your ST-Link hardware through Windows to WSL.

#### Option C: Arch Linux under WSL

1. Install the toolchain inside Arch Linux WSL:

    ```bash
    sudo pacman -Sy --needed base-devel arm-none-eabi-gcc arm-none-eabi-newlib stlink usbip hwdata
    ```

2. Proceed to the **USB Passthrough (WSL Setup)** section below to pass your ST-Link hardware through Windows to WSL.

---

## 🔌 USB Passthrough for WSL (Windows Host Setup)

> **Note:** Linux running under WSL cannot natively access host USB ports. If you are using Ubuntu WSL or Arch WSL, follow these steps to route your ST-Link hardware into the Linux environment.

### Step 1: Install `usbipd-win` on Windows
1. Open **PowerShell as Administrator** on your Windows host.
2. Install `usbipd-win`:

    ```powershell
    winget install --interactive --exact dorssel.usbipd-win
    ```

3. Restart PowerShell or reboot Windows to apply environment PATH changes.

### Step 2: Attach ST-Link to WSL
1. Plug your STM32 Nucleo board (ST-Link) into a USB port.
2. In **Administrator PowerShell**, list all connected USB devices:

    ```powershell
    usbipd list
    ```

3. Identify the **BUSID** of your ST-Link (e.g., `1-2` or `2-4`).
4. Bind the device (required only once):

    ```powershell
    usbipd bind --busid <BUSID>
    ```

5. Attach the device to your active WSL distribution:

    ```powershell
    usbipd attach --wsl --busid <BUSID> --auto-attach
    ```

6. Verify inside your Linux WSL terminal:

    ```bash
    lsusb
    ```

   *You should see an entry like: `STMicroelectronics ST-LINK/V2`.*

---

## 🔑 Configuring udev Rules (Linux / WSL Permission Fix)

When a USB device attaches to Linux, `/dev/bus/usb` nodes default to `root` ownership. Without udev rules, running flashing tools like `st-flash` will result in `Permission Denied` or `Could not open ST-Link` errors.

1. Create a udev rules file:

    ```bash
    sudo nano /etc/udev/rules.d/99-stlink.rules
    ```

2. Add the rule for STMicroelectronics hardware (Vendor ID `0483`):

    ```text
    SUBSYSTEM=="usb", ATTRS{idVendor}=="0483", MODE="0666"
    ```

3. Reload udev rules:

    ```bash
    sudo udevadm control --reload-rules
    sudo udevadm trigger
    ```

---

## 🔨 Building and Flashing

### 1. Build the Binary
Compile the project source using `make` or your configured build system:

```bash
make
```

*This produces a raw binary file in the output folder (e.g., `build/ADS-B_Receiver.bin`).*

### 2. Flash to the STM32
To write the binary to the microcontroller's main flash memory, run:

```bash
st-flash write build/ADS-B_Receiver.bin 0x08000000
```

#### Command Breakdown:
* **`st-flash`**: Command-line utility that communicates with the onboard ST-LINK debugger chip.
* **`write`**: Operation instructing the tool to flash binary data into memory.
* **`build/ADS-B_Receiver.bin`**: Path to the raw binary file output by the compiler. *(Note: Always flash `.bin` files, not `.elf` or `.o` files).*
* **`0x08000000`**: Target base memory address for Main Flash Memory on ARM Cortex-M processors. The STM32 bootloader automatically starts execution at this address upon reset.

---

## ❓ Troubleshooting & Common Issues

| Symptom | Cause | Solution |
| :--- | :--- | :--- |
| **`Found 0 stlink programmers`** | Device not attached or poor USB connection. | Check USB cable (must support data). Re-run `lsusb`. If on WSL, re-attach via `usbipd attach --wsl --busid <BUSID>`. |
| **`Permission Denied` when running `st-flash`** | User lacks read/write privileges to `/dev/bus/usb`. | Follow the **Configuring udev Rules** section above, or run with `sudo` as a workaround. |
| **WSL disconnects after flashing** | Board hardware reset breaks virtual USB bridge. | Re-attach the device from Windows PowerShell using `usbipd attach --wsl --busid <BUSID>`. |

---

## 📄 License

Distributed under the MIT License. See `LICENSE` for more details.