# KeyFob firmware - Raspberry Pi Pico SDK build
#
# Build:
#   cmake -B build -S . -DPICO_SDK_PATH=/path/to/pico-sdk -DPICO_BOARD=pico2
#   cmake --build build
# Output: build/keyfob.uf2  (drag onto the RP2350 BOOTSEL drive)
#
cmake_minimum_required(VERSION 3.13)

include(pico_sdk_import.cmake)

project(keyfob C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

# Waveshare RP2350-USB-A uses the RP2350A (same as Raspberry Pi Pico 2);
# Waveshare's own demos build with PICO_BOARD=pico2.
if(NOT DEFINED PICO_BOARD)
    set(PICO_BOARD pico2 CACHE STRING "Board type")
endif()

# Neutral test USB identity; override for production builds.
if(NOT DEFINED USB_VID)
    set(USB_VID 0x1234)
endif()
if(NOT DEFINED USB_PID)
    set(USB_PID 0x4001)
endif()

pico_sdk_init()

add_executable(keyfob)

target_sources(keyfob PRIVATE
    src/main.c
    src/proto.c
    src/store.c
    src/otp.c
    src/led.c
    src/presence.c
    src/typing.c
    src/usb_descriptors.c
    src/ws2812_init.c
    src/crypto/sha1.c
    src/crypto/sha256.c
    src/crypto/hmac.c
)

target_include_directories(keyfob PRIVATE
    src
    ${CMAKE_CURRENT_LIST_DIR}/../common
)

pico_generate_pio_header(keyfob ${CMAKE_CURRENT_LIST_DIR}/src/ws2812.pio)

target_compile_definitions(keyfob PRIVATE
    USB_VID=${USB_VID}
    USB_PID=${USB_PID}
)

target_compile_options(keyfob PRIVATE -Wall -Wextra)
target_link_libraries(keyfob PRIVATE
    pico_stdlib
    pico_multicore
    pico_rand
    hardware_pio
    hardware_flash       # store.c: flash_range_erase/program
    hardware_watchdog    # proto.c: watchdog_reboot
    hardware_sync        # store.c: save_and_disable_interrupts
    tinyusb_device
)

pico_add_extra_outputs(keyfob)  # .uf2 among outputs
