# Author: Beniot Phan (Phan Bao Tin)
cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(xiao_nrf52840_plus_qc LANGUAGES C)

target_include_directories(app PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/tests
)

target_sources(app PRIVATE
    src/main.c
    src/tests/test_silicon.c
    src/tests/test_clocks.c
    src/tests/test_compute.c
    src/tests/test_security.c
    src/tests/test_qspi.c
    src/tests/test_io_matrix.c
    src/tests/test_rf_ble.c
    src/tests/test_power.c
)

# Enforce C11 standard and strict warnings on application sources
set_property(TARGET app PROPERTY C_STANDARD 11)
target_compile_options(app PRIVATE -Wall -Wextra -Wno-unused-parameter)
