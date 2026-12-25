cmake_minimum_required(VERSION 3.21)
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
set(ARM_BIN "$ENV{HOME}/tools/stm32-devkit/toolchain/bin" CACHE PATH "Arm GNU bin")
set(CMAKE_C_COMPILER "${ARM_BIN}/arm-none-eabi-gcc")
set(CMAKE_ASM_COMPILER "${CMAKE_C_COMPILER}")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
project(FOC_PMSM_G473 C ASM)
set(cpu -mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb)
set(usb Middlewares/ST/STM32_USB_Device_Library)
set(hal Drivers/STM32G4xx_HAL_Driver)
set(ld "${CMAKE_CURRENT_SOURCE_DIR}/STM32G473RETX_FLASH.ld")
file(GLOB_RECURSE src CONFIGURE_DEPENDS Core/Src/*.c App_User/*.c USB_Device/*.c
    ${hal}/Src/*.c ${usb}/Core/Src/*.c ${usb}/Class/CDC/Src/*.c)
set(fw ${PROJECT_NAME}.elf)
add_executable(${fw} ${src} Core/Startup/startup_stm32g473retx.s)
target_include_directories(${fw} PRIVATE USB_Device/App USB_Device/Target Core/Inc
    ${hal}/Inc ${hal}/Inc/Legacy ${usb}/Core/Inc ${usb}/Class/CDC/Inc
    Drivers/CMSIS/Device/ST/STM32G4xx/Include Drivers/CMSIS/Include App_User)
target_compile_definitions(${fw} PRIVATE USE_HAL_DRIVER STM32G473xx $<$<CONFIG:Debug>:DEBUG>)
target_compile_options(${fw} PRIVATE ${cpu} --specs=nano.specs -ffunction-sections -fdata-sections
    -Wall $<$<COMPILE_LANGUAGE:C>:-std=gnu11> $<$<CONFIG:Debug>:-O0> $<$<CONFIG:Debug>:-g3> $<$<CONFIG:Release>:-Os>)
target_link_options(${fw} PRIVATE ${cpu} -T${ld} --specs=nosys.specs --specs=nano.specs
    -static -u _printf_float -Wl,--gc-sections,--print-memory-usage,-Map=${PROJECT_NAME}.map)
target_link_libraries(${fw} PRIVATE -Wl,--start-group c m -Wl,--end-group)
set_property(TARGET ${fw} PROPERTY LINK_DEPENDS "${ld}")
add_custom_command(TARGET ${fw} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex ${fw} ${PROJECT_NAME}.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary ${fw} ${PROJECT_NAME}.bin
    COMMAND ${ARM_BIN}/arm-none-eabi-size ${fw} VERBATIM)
