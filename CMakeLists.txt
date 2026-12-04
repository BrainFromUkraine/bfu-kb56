# SPDX-FileCopyrightText: 2026 BFU Electronics LTD
# SPDX-License-Identifier: Apache-2.0
cmake_minimum_required(VERSION 3.21)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/cmake/arm-none-eabi.cmake CACHE FILEPATH "")
project(bfu_kb56_fw C)

option(DEBUG_KEEP_SWD_IN_STOP "Keep SWD alive in Stop mode (higher sleep current)" OFF)

# BFU-KB56 keyboard PCB, STM32G030K6T6
set(TARGET bfu-kb56)
set(MCU_DEF STM32G030xx)
set(LDSCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/ld/stm32g030k6.ld)

add_executable(${TARGET}.elf
  src/app/app.c src/app/keymap.c src/app/fifo.c src/app/utf8.c
  src/hw/main.c src/hw/startup.c src/hw/boot.c src/hw/i2c_slave.c src/hw/matrix.c
  src/hw/led.c src/hw/power.c src/hw/flash.c)

target_include_directories(${TARGET}.elf PRIVATE
  src/app src/hw third_party/cmsis_core/Include third_party/cmsis_device_g0/Include)

target_compile_definitions(${TARGET}.elf PRIVATE ${MCU_DEF}
  $<$<BOOL:${DEBUG_KEEP_SWD_IN_STOP}>:DEBUG_KEEP_SWD_IN_STOP>)

set(CPU_FLAGS -mcpu=cortex-m0plus -mthumb)
target_compile_options(${TARGET}.elf PRIVATE ${CPU_FLAGS} -std=c11 -Os -g3
  -ffunction-sections -fdata-sections -fno-common
  -Wall -Wextra -Werror -Wshadow -Wdouble-promotion -Wundef)
target_link_options(${TARGET}.elf PRIVATE ${CPU_FLAGS} -T${LDSCRIPT} -nostartfiles
  -specs=nano.specs -specs=nosys.specs -Wl,--gc-sections -Wl,-Map=${TARGET}.map -Wl,--print-memory-usage)

# Firmware version, for the ESP32-S3 flasher's firmware.h
file(STRINGS src/app/protocol.h FW_VERSION_LINE REGEX "^#define FW_VERSION ")
string(REGEX REPLACE ".*\"(.*)\".*" "\\1" FW_VERSION "${FW_VERSION_LINE}")

add_custom_command(TARGET ${TARGET}.elf POST_BUILD
  COMMAND ${CMAKE_OBJCOPY} -O binary ${TARGET}.elf ${TARGET}.bin
  COMMAND ${CMAKE_OBJCOPY} -O ihex ${TARGET}.elf ${TARGET}.hex
  COMMAND ${CMAKE_SIZE} ${TARGET}.elf
  COMMAND ${CMAKE_COMMAND} -DBIN=${TARGET}.bin -DVERSION=${FW_VERSION}
          -DOUT=${CMAKE_CURRENT_SOURCE_DIR}/tools/esp32-flasher/firmware.h
          -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/esp32-flasher/firmware_h.cmake
  VERBATIM)

# flash target: any ST-LINK, connect under reset
add_custom_target(flash
  COMMAND openocd -f interface/stlink.cfg -f target/stm32g0x.cfg
          -c "reset_config srst_only srst_nogate connect_assert_srst"
          -c "program ${TARGET}.elf verify reset exit"
  DEPENDS ${TARGET}.elf USES_TERMINAL)
