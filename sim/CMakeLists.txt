# PC simulator: renders Bota's real UI code (firmware/main/app + core) with LVGL into PNG screenshots.
#   cmake -B build -DLVGL_DIR=/path/to/lvgl-v9.5.0 && cmake --build build -j && ./build/bota_sim out
# Without LVGL_DIR, LVGL v9.5.0 is fetched from GitHub.
cmake_minimum_required(VERSION 3.16)
project(bota_sim C)
set(CMAKE_C_STANDARD 11)

set(FW ${CMAKE_CURRENT_SOURCE_DIR}/../firmware/main)
set(LV_CONF_PATH ${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h CACHE STRING "" FORCE)
set(LV_BUILD_CONF_PATH ${CMAKE_CURRENT_SOURCE_DIR}/lv_conf.h CACHE STRING "" FORCE)

if(LVGL_DIR)
  add_subdirectory(${LVGL_DIR} lvgl)
else()
  include(FetchContent)
  FetchContent_Declare(lvgl GIT_REPOSITORY https://github.com/lvgl/lvgl.git GIT_TAG v9.5.0 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(lvgl)
endif()
target_include_directories(lvgl PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(lvgl PUBLIC LV_CONF_INCLUDE_SIMPLE=1)

file(GLOB APP_SRC CONFIGURE_DEPENDS ${FW}/app/*.c ${FW}/core/*.c ${FW}/fonts/*.c)
add_executable(bota_sim main_sim.c hal_sim.c mem_sim.c scene_app.c scene_regress.c scene_monkey.c ${APP_SRC})
target_include_directories(bota_sim PRIVATE ${FW}/app ${FW}/core ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(bota_sim PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
target_compile_definitions(bota_sim PRIVATE BOTA_SIM=1)
target_link_libraries(bota_sim PRIVATE lvgl m)
