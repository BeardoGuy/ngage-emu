# ngbox: an open stand-in for the Twister / UFS3 box on a Raspberry Pi Pico
# (docs/PICO-BOX.md).
#
# Pico firmware (needs the Pico SDK, PICO_SDK_PATH set):
#   cmake -S tools/ngflash/pico -B out/pico -G Ninja -DPICO_BOARD=pico
#   cmake --build out/pico          -> out/pico/ngbox.uf2
# Without the Pico SDK it builds the host test of the command parser:
#   cmake -S tools/ngflash/pico -B out/pico-host
#   cmake --build out/pico-host && ctest --test-dir out/pico-host
cmake_minimum_required(VERSION 3.13)

if(NOT DEFINED PICO_SDK_PATH AND DEFINED ENV{PICO_SDK_PATH})
    set(PICO_SDK_PATH $ENV{PICO_SDK_PATH})
endif()

if(PICO_SDK_PATH)
    include(${PICO_SDK_PATH}/external/pico_sdk_import.cmake)
    project(ngbox C CXX ASM)
    pico_sdk_init()
    add_executable(ngbox src/main.c src/box.c src/link_pico.c src/usb_descriptors.c)
    target_include_directories(ngbox PRIVATE src)
    target_compile_options(ngbox PRIVATE -Wall -Wextra)
    target_link_libraries(ngbox PRIVATE pico_stdlib hardware_uart hardware_adc
                          tinyusb_device tinyusb_board)
    # UART0 on GP0/GP1 is the phone's FBUS and USB is ngbox's own serial
    # port: no stdio on either
    pico_enable_stdio_uart(ngbox 0)
    pico_enable_stdio_usb(ngbox 0)
    pico_add_extra_outputs(ngbox)
else()
    project(ngbox_host C)
    enable_testing()
    add_executable(ngbox-test test/test_box.c src/box.c)
    target_include_directories(ngbox-test PRIVATE src)
    if(MSVC)
        string(REGEX REPLACE "/W[0-4]" "" CMAKE_C_FLAGS "${CMAKE_C_FLAGS}")
        target_compile_options(ngbox-test PRIVATE /W4 /WX)
    else()
        target_compile_options(ngbox-test PRIVATE -Wall -Wextra -Werror)
    endif()
    add_test(NAME ngbox-test COMMAND ngbox-test)
endif()
