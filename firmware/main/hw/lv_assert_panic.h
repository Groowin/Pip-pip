// SPDX-License-Identifier: MIT
// Included in front of every LVGL source (see the top CMakeLists.txt). When a check of its own fails, LVGL
// stops in an endless loop: the screen freezes until the watchdog restarts the board 10 s later, and nobody
// learns where. Panic at once instead, with the place in the crash report that Settings shows.
#pragma once
#ifndef __ASSEMBLER__
#include <assert.h>
#define LV_ASSERT_HANDLER __assert_func(__FILE__, __LINE__, __func__, "LVGL");
#endif
