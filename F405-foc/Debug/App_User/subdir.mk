################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../App_User/FOC_math.c \
../App_User/FOC_utils.c \
../App_User/drv8323.c \
../App_User/hfi_lpf.c \
../App_User/hfi_sdft.c \
../App_User/impedance_control.c \
../App_User/lpf.c \
../App_User/ma730.c \
../App_User/motor.c \
../App_User/pid_utils.c \
../App_User/pll.c \
../App_User/pll_filter.c \
../App_User/self_commissioning.c \
../App_User/sf_motion_com.c \
../App_User/sf_motion_usb_com.c \
../App_User/sliding_mode_observer.c \
../App_User/stm32f405_link.c \
../App_User/storage.c \
../App_User/trajectory.c 

OBJS += \
./App_User/FOC_math.o \
./App_User/FOC_utils.o \
./App_User/drv8323.o \
./App_User/hfi_lpf.o \
./App_User/hfi_sdft.o \
./App_User/impedance_control.o \
./App_User/lpf.o \
./App_User/ma730.o \
./App_User/motor.o \
./App_User/pid_utils.o \
./App_User/pll.o \
./App_User/pll_filter.o \
./App_User/self_commissioning.o \
./App_User/sf_motion_com.o \
./App_User/sf_motion_usb_com.o \
./App_User/sliding_mode_observer.o \
./App_User/stm32f405_link.o \
./App_User/storage.o \
./App_User/trajectory.o 

C_DEPS += \
./App_User/FOC_math.d \
./App_User/FOC_utils.d \
./App_User/drv8323.d \
./App_User/hfi_lpf.d \
./App_User/hfi_sdft.d \
./App_User/impedance_control.d \
./App_User/lpf.d \
./App_User/ma730.d \
./App_User/motor.d \
./App_User/pid_utils.d \
./App_User/pll.d \
./App_User/pll_filter.d \
./App_User/self_commissioning.d \
./App_User/sf_motion_com.d \
./App_User/sf_motion_usb_com.d \
./App_User/sliding_mode_observer.d \
./App_User/stm32f405_link.d \
./App_User/storage.d \
./App_User/trajectory.d 


# Each subdirectory must supply rules for building sources it contributes
App_User/%.o App_User/%.su App_User/%.cyclo: ../App_User/%.c App_User/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F405xx -c -I../Core/Inc -I../USB_DEVICE/App -I../USB_DEVICE/Target -I../Drivers/STM32F4xx_HAL_Driver/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy -I../Middlewares/ST/STM32_USB_Device_Library/Core/Inc -I../Middlewares/ST/STM32_USB_Device_Library/Class/CDC/Inc -I../Drivers/CMSIS/Device/ST/STM32F4xx/Include -I../Drivers/CMSIS/Include -I../App_User -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -ftls-model=local-exec -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-App_User

clean-App_User:
	-$(RM) ./App_User/FOC_math.cyclo ./App_User/FOC_math.d ./App_User/FOC_math.o ./App_User/FOC_math.su ./App_User/FOC_utils.cyclo ./App_User/FOC_utils.d ./App_User/FOC_utils.o ./App_User/FOC_utils.su ./App_User/drv8323.cyclo ./App_User/drv8323.d ./App_User/drv8323.o ./App_User/drv8323.su ./App_User/hfi_lpf.cyclo ./App_User/hfi_lpf.d ./App_User/hfi_lpf.o ./App_User/hfi_lpf.su ./App_User/hfi_sdft.cyclo ./App_User/hfi_sdft.d ./App_User/hfi_sdft.o ./App_User/hfi_sdft.su ./App_User/impedance_control.cyclo ./App_User/impedance_control.d ./App_User/impedance_control.o ./App_User/impedance_control.su ./App_User/lpf.cyclo ./App_User/lpf.d ./App_User/lpf.o ./App_User/lpf.su ./App_User/ma730.cyclo ./App_User/ma730.d ./App_User/ma730.o ./App_User/ma730.su ./App_User/motor.cyclo ./App_User/motor.d ./App_User/motor.o ./App_User/motor.su ./App_User/pid_utils.cyclo ./App_User/pid_utils.d ./App_User/pid_utils.o ./App_User/pid_utils.su ./App_User/pll.cyclo ./App_User/pll.d ./App_User/pll.o ./App_User/pll.su ./App_User/pll_filter.cyclo ./App_User/pll_filter.d ./App_User/pll_filter.o ./App_User/pll_filter.su ./App_User/self_commissioning.cyclo ./App_User/self_commissioning.d ./App_User/self_commissioning.o ./App_User/self_commissioning.su ./App_User/sf_motion_com.cyclo ./App_User/sf_motion_com.d ./App_User/sf_motion_com.o ./App_User/sf_motion_com.su ./App_User/sf_motion_usb_com.cyclo ./App_User/sf_motion_usb_com.d ./App_User/sf_motion_usb_com.o ./App_User/sf_motion_usb_com.su ./App_User/sliding_mode_observer.cyclo ./App_User/sliding_mode_observer.d ./App_User/sliding_mode_observer.o ./App_User/sliding_mode_observer.su ./App_User/stm32f405_link.cyclo ./App_User/stm32f405_link.d ./App_User/stm32f405_link.o ./App_User/stm32f405_link.su ./App_User/storage.cyclo ./App_User/storage.d ./App_User/storage.o ./App_User/storage.su ./App_User/trajectory.cyclo ./App_User/trajectory.d ./App_User/trajectory.o ./App_User/trajectory.su

.PHONY: clean-App_User

