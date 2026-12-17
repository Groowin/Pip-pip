// SPDX-License-Identifier: MIT
// Small pure rules shared by the app: game pacing, alarm loudness and JSON text escaping. Pure C.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CATCH_GAP_MAX_MS  1100   /* time between falling apples at score 0 */
#define CATCH_GAP_MIN_MS  420    /* fastest pace, reached at high scores */
#define ALARM_MIN_VOLUME  60     /* the alarm is always audible, even with sounds off */
#define ALARM_MAX_RING_S  300    /* an unanswered alarm stops after 5 minutes */

/* Milliseconds until the next apple in the catch game; never below CATCH_GAP_MIN_MS. */
uint32_t catch_spawn_gap_ms(int score);

/* Speaker volume (0..100) while the alarm rings: the user's volume, but at least ALARM_MIN_VOLUME. */
int alarm_volume(int volume);

/* True when an alarm that started ringing at `started` has rung long enough to stop by itself. */
bool alarm_timed_out(int64_t started, int64_t now);

/* Copies src into dst as the inside of a JSON string ("" and \ escaped, control chars as \u00XX).
 * Always NUL-terminates when cap > 0 and never cuts an escape or a UTF-8 character in half.
 * Returns the number of bytes written (without the NUL). */
size_t json_escape(char *dst, size_t cap, const char *src);

#ifdef __cplusplus
}
#endif
