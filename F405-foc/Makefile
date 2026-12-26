# Standalone CLI Makefile for F405-foc (foc_v2 + SF-Motion port)
# Builds the exact same sources as STM32CubeIDE into build/F405-foc.{elf,bin,hex}

TOOLCHAIN_BIN := $(wildcard $(HOME)/tools/stm32-devkit/toolchain/bin)
CROSS_PREFIX  := $(if $(TOOLCHAIN_BIN),$(TOOLCHAIN_BIN)/arm-none-eabi-,arm-none-eabi-)
CC            := $(CROSS_PREFIX)gcc
OBJCOPY       := $(CROSS_PREFIX)objcopy
SIZE          := $(CROSS_PREFIX)size

BUILD_DIR := build
TARGET    := $(BUILD_DIR)/F405-foc

INCLUDES := \
	-IApp_User \
	-ICore/Inc \
	-IUSB_DEVICE/App \
	-IUSB_DEVICE/Target \
	-IDrivers/STM32F4xx_HAL_Driver/Inc \
	-IDrivers/STM32F4xx_HAL_Driver/Inc/Legacy \
	-IMiddlewares/ST/STM32_USB_Device_Library/Core/Inc \
	-IMiddlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc \
	-IDrivers/CMSIS/Device/ST/STM32F4xx/Include \
	-IDrivers/CMSIS/Include

C_SRCS := \
	$(wildcard App_User/*.c) \
	$(wildcard Core/Src/*.c) \
	$(wildcard USB_DEVICE/App/*.c) \
	$(wildcard USB_DEVICE/Target/*.c) \
	$(wildcard Drivers/STM32F4xx_HAL_Driver/Src/*.c) \
	$(wildcard Middlewares/ST/STM32_USB_Device_Library/Core/Src/*.c) \
	$(wildcard Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Src/*.c)

ASM_SRCS := Core/Startup/startup_stm32f405rgtx.s

CPU_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
CFLAGS    := $(CPU_FLAGS) -std=gnu11 -O2 -g3 -Wall -Wextra \
             -ffunction-sections -fdata-sections \
             -DUSE_HAL_DRIVER -DSTM32F405xx $(INCLUDES) --specs=nano.specs
LDFLAGS   := $(CPU_FLAGS) -TSTM32F405RGTX_FLASH.ld --specs=nosys.specs --specs=nano.specs \
             -Wl,-Map=$(TARGET).map -Wl,--gc-sections -static \
             -Wl,--start-group -lc -lm -Wl,--end-group

OBJS := $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS)) \
        $(patsubst %.s,$(BUILD_DIR)/%.o,$(ASM_SRCS))
DEPS := $(OBJS:.o=.d)

RUST_TARGET  := thumbv7em-none-eabihf
RUST_PROFILE ?= dev
RUST_DIR     := $(if $(filter release,$(RUST_PROFILE)),release,debug)
RUST_LIB     := Rust/target/$(RUST_TARGET)/$(RUST_DIR)/libfoc_rust.a
RUST_CARGO   := PATH="$$HOME/.cargo/bin:$$PATH" cargo

.PHONY: all clean test rust-check-sources

all: $(TARGET).elf $(TARGET).bin $(TARGET).hex
	$(SIZE) $(TARGET).elf

$(RUST_LIB): rust-check-sources
	$(RUST_CARGO) build --manifest-path Rust/Cargo.toml --target-dir Rust/target --target $(RUST_TARGET) --profile $(RUST_PROFILE) --locked

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD_DIR)/%.o: %.s
	@mkdir -p $(dir $@)
	$(CC) $(CPU_FLAGS) -g3 -c $< -o $@

$(TARGET).elf: $(OBJS) $(RUST_LIB) STM32F405RGTX_FLASH.ld
	$(CC) $(OBJS) $(RUST_LIB) $(LDFLAGS) -o $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(TARGET).hex: $(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

test: tests/test_foc_v2.c
	@mkdir -p $(BUILD_DIR)
	cc -std=gnu11 -O2 -Wall -Wextra -Werror -IApp_User \
		tests/test_foc_v2.c \
		App_User/FOC_math.c \
		App_User/FOC_utils.c \
		App_User/self_commissioning.c \
		App_User/storage.c \
		App_User/sliding_mode_observer.c \
		App_User/pll.c \
		App_User/hfi_sdft.c \
		App_User/hfi_lpf.c \
		App_User/impedance_control.c \
		App_User/trajectory.c \
		App_User/lpf.c \
		App_User/pll_filter.c \
		App_User/motor.c \
		App_User/pid_utils.c \
		App_User/sf_motion_usb_com.c \
		-lm -o $(BUILD_DIR)/test_foc_v2
	./$(BUILD_DIR)/test_foc_v2

clean:
	rm -rf $(BUILD_DIR)
