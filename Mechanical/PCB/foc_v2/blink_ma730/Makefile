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

# Bounded RAM trials, one cycle by default or three with bench24repeat.
build/bench24repeat.elf: BENCH_DURATION = -DBENCH24_REPEAT
build/bench24slow.elf: BENCH_DURATION = -DBENCH24_SLOW
build/bench24parallel.elf: BENCH_DURATION = -DBENCH24_REPEAT -DBENCH24_PARALLEL
build/open24.elf: BENCH_DURATION = -DBENCH24_REPEAT -DOPEN24
build/run24.elf: BENCH_DURATION = -DBENCH24_REPEAT -DOPEN24 -DRUN24
build/hold24.elf build/hold25.elf build/hold26.elf build/slow20r015.elf build/slow20.elf build/slowrpm.elf build/ramp200.elf build/run24.elf build/open24.elf build/bench24.elf build/bench24slow.elf build/bench24repeat.elf build/bench24parallel.elf: align/load_check.h $(SRC) align/align.c align/vector.h align/paired.h align/test_vector.c align/limits.h align/ram.ld Makefile
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DBENCH24_45 $(BENCH_DURATION) -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK -DMATCH_LOW align/test_vector.c -o $@.test
	./$@.test
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 -DVECTOR_TEST -DBENCH24_45 $(BENCH_DURATION) -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK -DMATCH_LOW $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

build/hold24.elf build/hold25.elf build/hold26.elf: BENCH_DURATION = -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200 -DSLOW_RPM -DHOLD_RPM=$(patsubst build/hold%.elf,%,$@)
build/hold24.elf build/hold25.elf build/hold26.elf: align/ramp200.h align/ramp_drive.h
build/slow20r015.elf: SHUNT_FLAGS = -DSHUNT_R015
build/slow20r015.elf: | test-current-15
build/slow20.elf build/slow20r015.elf: BENCH_DURATION = -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200 -DSLOW_RPM -DOPEN_CAP20 $(SHUNT_FLAGS)
build/slow20.elf build/slow20r015.elf: align/ramp200.h align/ramp_drive.h align/test_ramp.c | test-slow20
.PHONY: test-slow20
test-slow20:
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DBENCH24_45 -DMATCH_LOW -DC_RESPONSE -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200 -DSLOW_RPM -DOPEN_CAP20 align/test_ramp.c -o build/test_slow20
	./build/test_slow20
build/slowrpm.elf: BENCH_DURATION = -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200 -DSLOW_RPM
build/slowrpm.elf: align/ramp200.h align/ramp_drive.h align/test_ramp.c | test-slowrpm
.PHONY: test-slowrpm
test-slowrpm:
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DBENCH24_45 -DMATCH_LOW -DC_RESPONSE -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200 -DSLOW_RPM align/test_ramp.c -o build/test_slowrpm
	./build/test_slowrpm
build/ramp200.elf: BENCH_DURATION = -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200
build/ramp200.elf: align/ramp200.h align/ramp_drive.h align/test_ramp.c | test-ramp
.PHONY: test-ramp
test-ramp:
	mkdir -p build
	cc -Wall -Wextra -Werror -DVECTOR_TEST -DBENCH24_45 -DMATCH_LOW -DC_RESPONSE -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DRAMP200 align/test_ramp.c -o build/test_ramp
	./build/test_ramp

ROTOR_FLAGS = -DVECTOR_TEST -DBENCH24_45 -DBENCH24_REPEAT -DOPEN24 -DRUN24 -DROTOR_VOLTAGE -DPAIRED -DOFF_BASE -DSTEP_ZERO -DC_LEAD -DC_RESPONSE -DEARLY_C -DLOAD_CHECK -DMATCH_LOW
.PHONY: test-rotor
test-rotor:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) align/test_rotor.c -o build/test_rotor
	./build/test_rotor
build/servo24.elf: ROTOR_FLAGS += -DSERVO24
build/servo24.elf: align/servo.h | test-servo
.PHONY: test-servo
test-servo:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) -DSERVO24 -DSWEEP_500 -DPI_CENTER -DPI_SLOW -DSHUNT_R015 -DSYNC_R002 align/test_servo.c -o build/test_servo
	./build/test_servo
build/center300.elf: ROTOR_FLAGS += -DHOLD_24
build/center500.elf build/center300.elf build/servo24.elf: ROTOR_FLAGS += -DSWEEP_500
build/centerprobe.elf: ROTOR_FLAGS += -DSENSE_ONLY
build/centerprobe.elf build/center15.elf build/center500.elf build/center300.elf build/servo24.elf: ROTOR_FLAGS += -DPI_CENTER -DPI_SLOW -DSHUNT_R015 -DTWO_SHUNT_AB
build/centerprobe.elf build/center15.elf build/center500.elf build/center300.elf build/servo24.elf: align/adc_center.h | test-center15
.PHONY: test-center15
test-center15:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) -DPI_SLOW -DPI_CENTER -DSHUNT_R015 -DSYNC_R002 align/test_current_pi.c -o build/test_center15
	./build/test_center15
build/pi15wide.elf: ROTOR_FLAGS += -DPI_ADC_WINDOW
build/pi15wide.elf build/pi15slow.elf: ROTOR_FLAGS += -DPI_SLOW -DSHUNT_R015 -DTWO_SHUNT_AB
build/pi15slow.elf: | test-pi-slow
build/pi15wide.elf: | test-pi-wide
.PHONY: test-pi-wide
test-pi-wide:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) -DPI_SLOW -DPI_ADC_WINDOW -DSHUNT_R015 -DSYNC_R002 align/test_current_pi.c -o build/test_pi_wide
	./build/test_pi_wide
.PHONY: test-pi-slow
test-pi-slow:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) -DPI_SLOW -DSHUNT_R015 -DSYNC_R002 align/test_current_pi.c -o build/test_pi_slow
	./build/test_pi_slow
DQ_TARGETS = build/centerprobe.elf build/center15.elf build/center500.elf build/center300.elf build/servo24.elf build/pi15wide.elf build/pi15slow.elf build/dq4x.elf build/dq24.elf build/dqab.elf build/dqab15.elf build/sense15.elf
build/sense15.elf: ROTOR_FLAGS += -DSENSE_ONLY -DTWO_SHUNT_AB
build/sense15.elf build/dqab15.elf: ROTOR_FLAGS += -DSHUNT_R015
build/sense15.elf build/dqab15.elf: | test-current-15
build/dqab15.elf build/dqab.elf: ROTOR_FLAGS += -DTWO_SHUNT_AB
build/dq4x.elf: ROTOR_FLAGS += -DSYNC_FOUR
$(DQ_TARGETS): ROTOR_FLAGS += -DCURRENT_DQ -DSYNC_R002
$(DQ_TARGETS): align/adc_sync.h
$(DQ_TARGETS): align/current_pi.h align/current_feedback.h | test-current-pi
$(DQ_TARGETS) build/rotor.elf: $(SRC) align/align.c align/rotor.h align/rotor_drive.h align/ramp200.h align/vector.h align/paired.h align/load_check.h align/limits.h align/ram.ld Makefile | test-rotor
	arm-none-eabi-gcc $(FLAGS) -O2 -DROTOR_ALIGN -DBOARD_VALIDATED=1 $(ROTOR_FLAGS) $(SRC) align/align.c -Talign/ram.ld -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@

.PHONY: test-current-15
test-current-15:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) -DSHUNT_R015 align/test_current_pi.c -o build/test_current_15
	./build/test_current_15

.PHONY: test-current-pi
test-current-pi:
	mkdir -p build
	cc -O2 -Wall -Wextra -Werror $(ROTOR_FLAGS) align/test_current_pi.c -o build/test_current_pi
	./build/test_current_pi

# Standalone USB-C control and an SRAM image for non-persistent checks.
SERVO_USB_FLAGS = $(ROTOR_FLAGS) -DSERVO24 -DSWEEP_500 -DPI_CENTER -DPI_SLOW -DSHUNT_R015 -DTWO_SHUNT_AB -DCURRENT_DQ -DSYNC_R002 -DSERVO_USB -DROTOR_ALIGN -DBOARD_VALIDATED=1
build/servo_usb.elf: SERVO_LD = flash.ld
build/servo_usb.elf: FLAGS += -DSERVO_FLASH
build/servo_usb_ram.elf: SERVO_LD = align/ram.ld
build/servo_usb.elf build/servo_usb_ram.elf: $(SRC) $(USB_SRC) align/align.c $(wildcard align/*.h usb/*.h) flash.ld align/ram.ld Makefile
	mkdir -p build
	arm-none-eabi-gcc $(FLAGS) -O2 $(USB_FLAGS) $(SERVO_USB_FLAGS) $(SRC) $(USB_SRC) align/align.c -T$(SERVO_LD) -nostartfiles -Wl,--gc-sections -o $@
	arm-none-eabi-size $@
