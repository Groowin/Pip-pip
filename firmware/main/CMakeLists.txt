file(GLOB BOTA_SRCS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/core/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/app/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/fonts/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/hw/*.c")

idf_component_register(
    SRCS ${BOTA_SRCS}
    INCLUDE_DIRS "." "core" "app" "fonts" "hw"
    LDFRAGMENTS "linker.lf"
    REQUIRES nvs_flash esp_wifi esp_netif esp_event esp_http_client esp_timer esp_driver_gpio
             esp_driver_i2c esp_driver_usb_serial_jtag esp_app_format espcoredump mbedtls lwip bt)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)

# LVGL calls the allocator in hw/lv_mem_psram.c; nothing in main does, so the linker has to be told.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u lv_malloc_core")
