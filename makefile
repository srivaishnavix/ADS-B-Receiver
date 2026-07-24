# ==============================================================================
# Bare-Metal Makefile for STM32F446RE ADS-B Receiver
#
# Build from Windows with:
#   mingw32-make              — production firmware (DMA capture + decoder)
#   mingw32-make DIAGNOSTIC=1 — Stage 1 diagnostic (UART + edge counting only)
#   mingw32-make test         — host-runnable unit tests (native gcc)
#   mingw32-make clean
# ==============================================================================

# --- Toolchain ----------------------------------------------------------------
PREFIX    = arm-none-eabi-
CC        = $(PREFIX)gcc
OBJCOPY   = $(PREFIX)objcopy
SIZE      = $(PREFIX)size

# --- Directories --------------------------------------------------------------
SRC_DIR   = src
INC_DIR   = inc
BUILD_DIR = build
TEST_DIR  = tests

# --- Target -------------------------------------------------------------------
TARGET    = $(BUILD_DIR)/adsb_receiver

# --- Source files -------------------------------------------------------------
ASM_SRC   = startup_stm32f446xx.s
LDSCRIPT  = linker_script.ld

# Common sources (always compiled)
COMMON_SRC = $(SRC_DIR)/rcc_clock.c \
             $(SRC_DIR)/uart_debug.c

# Production-only sources
PROD_SRC   = $(SRC_DIR)/main.c \
             $(SRC_DIR)/timer_capture.c \
             $(SRC_DIR)/dma_capture.c \
             $(SRC_DIR)/adsb_decoder.c

# Diagnostic-only sources
DIAG_SRC   = $(SRC_DIR)/main_diag.c \
             $(SRC_DIR)/timer_capture.c

# Select sources based on build mode
ifdef DIAGNOSTIC
  C_SRC = $(COMMON_SRC) $(DIAG_SRC)
else
  C_SRC = $(COMMON_SRC) $(PROD_SRC)
endif

# Object files
C_OBJ   = $(patsubst $(SRC_DIR)/%.c,$(BUILD_DIR)/%.o,$(C_SRC))
ASM_OBJ = $(patsubst %.s,$(BUILD_DIR)/%.o,$(ASM_SRC))
OBJECTS = $(C_OBJ) $(ASM_OBJ)

# --- Compiler & Linker Flags -------------------------------------------------
CPU       = -mcpu=cortex-m4 -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16

CFLAGS    = $(CPU) \
            -std=c11 \
            -Wall -Wextra -Wshadow -Wundef \
            -g -O2 \
            -I$(INC_DIR) \
            -ffunction-sections -fdata-sections \
            -ffreestanding

ifdef DIAGNOSTIC
  CFLAGS += -DDIAGNOSTIC_BUILD=1
endif

LDFLAGS   = $(CPU) \
            -T$(LDSCRIPT) \
            -nostartfiles \
            --specs=nosys.specs \
            -Wl,-Map=$(TARGET).map \
            -Wl,--gc-sections \
            -lnosys -lgcc

# ==============================================================================
# Build Rules
# ==============================================================================

.PHONY: all clean test size

all: $(TARGET).bin $(TARGET).elf size

# Compile C sources
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# Compile startup assembly
$(BUILD_DIR)/%.o: %.s | $(BUILD_DIR)
	$(CC) $(CPU) -c $< -o $@

# Link
$(TARGET).elf: $(OBJECTS)
	$(CC) $(OBJECTS) $(LDFLAGS) -o $@

# Binary for flashing
$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

# Print size info
size: $(TARGET).elf
	$(SIZE) $<

# Create build directory (Windows-compatible)
$(BUILD_DIR):
	@cmd /c "if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)"

# Clean (Windows-compatible)
clean:
	@cmd /c "if exist $(BUILD_DIR) rmdir /s /q $(BUILD_DIR)"

# ==============================================================================
# Host Unit Tests (native gcc, not ARM cross-compiler)
# ==============================================================================
HOST_CC = gcc

test: $(BUILD_DIR) $(BUILD_DIR)/test_adsb.exe
	@echo.
	@echo === Running ADS-B unit tests ===
	@$(BUILD_DIR)/test_adsb.exe

$(BUILD_DIR)/test_adsb.exe: $(TEST_DIR)/test_adsb.c $(SRC_DIR)/adsb_decoder.c
	$(HOST_CC) -std=c11 -Wall -Wextra -g -O0 \
	    -I$(INC_DIR) -DHOST_TEST=1 \
	    $^ -o $@
