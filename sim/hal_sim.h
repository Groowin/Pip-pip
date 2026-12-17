// SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "hal.h"

void sim_advance(uint32_t ms);
void sim_advance_wall(int64_t s);
void sim_set_now(int64_t epoch);
void sim_set_battery(int pct, bool charging);
void sim_set_net(hal_net_state_t st);
void sim_set_tilt(float x, float y);
void sim_push_ai(const char *face, const char *text, const char *heard, const char *action);
int sim_brightness(void);
bool sim_take_alarm_heard(void);  /* an audible alarm sound was played since the last call */
