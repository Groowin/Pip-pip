# Bota firmware for the Waveshare ESP32-S3-Touch-AMOLED-1.75C (ESP-IDF >= 5.5.5)
cmake_minimum_required(VERSION 3.16)
set(PROJECT_VER "2.4.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(bota)

# What LVGL does when a check of its own fails: see the header
idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${lvgl_lib} PRIVATE "SHELL:-include ${CMAKE_SOURCE_DIR}/main/hw/lv_assert_panic.h")
