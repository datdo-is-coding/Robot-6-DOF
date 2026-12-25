CUBE ?= $(HOME)/STM32Cube/Repository/STM32Cube_FW_F4_V1.28.3
CMSIS := $(CUBE)/Drivers/CMSIS
DEVICE := $(CMSIS)/Device/ST/STM32F4xx
TEMPLATES := $(DEVICE)/Source/Templates
SRC := main.c $(TEMPLATES)/system_stm32f4xx.c $(TEMPLATES)/gcc/startup_stm32f405xx.s
FLAGS := -mcpu=cortex-m4 -mthumb -Og -g3 -Wall -Wextra -Werror -ffunction-sections -fdata-sections \
         -DSTM32F405xx -DHSE_VALUE=8000000U -I$(CMSIS)/Include -I$(DEVICE)/Include
OUT := build/blink_ma730
.PHONY: all
all: $(OUT).bin

$(OUT).elf: $(SRC) flash.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) $(SRC) -Tflash.ld -nostartfiles -Wl,--gc-sections,-Map=$(OUT).map -o $@
	arm-none-eabi-size $@

build/%.bin: build/%.elf
	arm-none-eabi-objcopy -O binary $< $@

HAL := $(CUBE)/Drivers/STM32F4xx_HAL_Driver
USB := $(CUBE)/Middlewares/ST/STM32_USB_Device_Library
EXAMPLE := $(CUBE)/Projects/STM324xG_EVAL/Applications/USB_Device/CDC_Standalone
USB_SRC := usb/stream.c usb/usbd_conf.c usb/usbd_desc.c \
  $(addprefix $(HAL)/Src/stm32f4xx_,hal_pcd.c hal_pcd_ex.c ll_usb.c hal_gpio.c hal_cortex.c) \
  $(addprefix $(USB)/Core/Src/,usbd_core.c usbd_ctlreq.c usbd_ioreq.c) $(USB)/Class/CDC/Src/usbd_cdc.c
USB_FLAGS := -DMA730_USB -Iusb -I$(HAL)/Inc -I$(USB)/Core/Inc -I$(USB)/Class/CDC/Inc -I$(EXAMPLE)/Inc
.PHONY: usb
usb: build/ma730_usb.bin

build/ma730_usb.elf: $(SRC) $(USB_SRC) $(wildcard usb/*.h) flash.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) $(USB_FLAGS) $(SRC) $(USB_SRC) -Tflash.ld -nostartfiles -Wl,--gc-sections,-Map=build/ma730_usb.map -o $@
	arm-none-eabi-size $@

.PHONY: fast
fast: build/ma732_fast.bin

build/ma732_fast.elf: $(SRC) $(USB_SRC) $(wildcard usb/*.h fast/*.h) fast/acquire.c flash.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) $(USB_FLAGS) -O2 -DFAST_CAPTURE -DPERIOD_TICKS=112 -Ifast $(SRC) $(USB_SRC) fast/acquire.c -Tflash.ld -nostartfiles -Wl,--gc-sections,-Map=build/ma732_fast.map -o $@
	arm-none-eabi-size $@

.PHONY: align
align: build/align.elf

build/align.elf: $(SRC) align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections,-Map=build/align.map -o $@
	arm-none-eabi-size $@

.PHONY: test-align
test-align:
	mkdir -p build
	cc -Wall -Wextra -Werror align/test_limits.c -o build/test_limits
	./build/test_limits

.PHONY: sense
sense: build/sense.elf

build/sense.elf: $(filter-out main.c,$(SRC)) align/sense.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 $(filter-out main.c,$(SRC)) align/sense.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

.PHONY: probe
probe: build/probe.elf

build/probe.elf: $(SRC) align/diag.h align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DLOW_SIDE_PROBE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/logic.elf: $(filter-out main.c,$(SRC)) align/logic.c align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 $(filter-out main.c,$(SRC)) align/logic.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@

.PHONY: drv-check
drv-check: build/drv_check.elf

build/drv_check.elf: $(SRC) align/diag.h align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DDRV_CHECK_ONLY $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

# Manually triggered RAM-only 12 V test. No drive command on boot.
build/align12.elf: $(SRC) align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

# Separate 6% trial, keeping the 5% baseline unchanged.
build/align12_6pct.elf: align/test_limits.c $(SRC) align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DALIGN_6PCT align/test_limits.c -o build/test_6pct
	./build/test_6pct
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DALIGN_6PCT $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/pulse_b.elf: $(SRC) align/align.c align/pulse_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/burst_b.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/burst_a.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DBURST_A_TO_B $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/scan_b.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/scan_a.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DBURST_A_TO_B $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/scan_ac.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DBURST_A_TO_C $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/scan_ca.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DBURST_C_TO_A $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/scan_bc.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DBURST_B_TO_C $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/scan_cb.elf: $(SRC) align/align.c align/burst_b.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DBURST_C_TO_B $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

.PHONY: test-six
test-six:
	mkdir -p build
	cc -Wall -Wextra -Werror align/test_six.c -o build/test_six
	./build/test_six

build/six12.elf: $(SRC) align/align.c align/burst_b.h align/six_step.h align/limits.h align/ram.ld Makefile | test-six
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DSIX_STEP $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/noise.elf: $(SRC) align/diag.h align/noise.h align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DDRV_CHECK_ONLY -DSTATIC_NOISE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@
build/noise_reverse.elf: $(SRC) align/diag.h align/noise.h align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DDRV_CHECK_ONLY -DSTATIC_NOISE -DREVERSE_NOISE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/wave.elf: $(SRC) align/align.c align/burst_b.h align/scope.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DBURST_A_TO_B -DWAVE_CAPTURE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/compare.elf: $(SRC) align/diag.h align/adc_compare.h align/align.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DDRV_CHECK_ONLY -DADC_COMPARE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/serial12.elf: $(SRC) align/align.c align/burst_b.h align/six_step.h align/limits.h align/ram.ld Makefile | test-six
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DPULSE_B -DBURST_B -DDELAY_SCAN -DSIX_STEP -DSERIAL_SHUNTS $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

.PHONY: test-vector
test-vector:
	mkdir -p build
	cc -Wall -Wextra -Werror align/test_vector.c -o build/test_vector
	./build/test_vector

build/vector12.elf: $(SRC) align/align.c align/vector.h align/limits.h align/ram.ld Makefile | test-vector
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/vector6.elf: $(SRC) align/align.c align/vector.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DALIGN_6PCT align/test_vector.c -o build/test_vector6
	./build/test_vector6
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DALIGN_6PCT $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/vector9.elf: $(SRC) align/align.c align/vector.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT align/test_vector.c -o build/test_vector9
	./build/test_vector9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/bfirst9.elf: $(SRC) align/align.c align/vector.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT align/test_vector.c -o build/test_vector9
	./build/test_vector9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DB_FIRST -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/paired9.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED align/test_vector.c -o build/test_paired9
	./build/test_paired9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/adc2v.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DSENSE_ADC2 align/test_vector.c -o build/test_paired9
	./build/test_paired9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DSENSE_ADC2 $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/two9.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DTWO_LEGS align/test_vector.c -o build/test_two9
	./build/test_two9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DTWO_LEGS $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/drift.elf: $(SRC) align/align.c align/paired.h align/limits.h align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DDRV_CHECK_ONLY -DPAIRED -DDRIFT_TEST $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/offbase.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE align/test_vector.c -o build/test_offbase
	./build/test_offbase
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


build/stepzero.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO align/test_vector.c -o build/test_stepzero
	./build/test_stepzero
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


build/clead.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD align/test_vector.c -o build/test_clead
	./build/test_clead
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


build/cresponse.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE align/test_vector.c -o build/test_cresponse
	./build/test_cresponse
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


build/earlyc.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C align/test_vector.c -o build/test_earlyc
	./build/test_earlyc
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


build/c10k.elf: $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DC_10K align/test_vector.c -o build/test_c10k
	./build/test_c10k
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DC_10K $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


build/load9.elf: align/load_check.h $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK align/test_vector.c -o build/test_load9
	./build/test_load9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@



build/match9.elf: align/load_check.h $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK -DMATCH_LOW align/test_vector.c -o build/test_match9
	./build/test_match9
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK -DMATCH_LOW $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@



build/pincheck.elf: align/pincheck.h $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE align/test_vector.c -o build/test_pincheck
	./build/test_pincheck
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DPIN_CHECK -DVECTOR_TEST -DVECTOR_9PCT -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@


