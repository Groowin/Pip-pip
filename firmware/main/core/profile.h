// SPDX-License-Identifier: MIT
// The owner's profile and the Wi-Fi / AI bridge settings, written from the web flasher page over
// USB (Web Serial). Pure C, host-tested.
//
// Protocol, one line each way:
//   page -> device  EDITH ?                       device answers with the current values
//   page -> device  EDITH {"owner":"Алмас",...}   only the keys given change; all or nothing
//   device -> page  EDITH {"owner":...,"pass":true,...}   (the Wi-Fi password is never sent back)
//                   EDITH OK | EDITH ERR <key>
// Keys: owner, phone, link, bday ("MM-DD"), ssid, pass, bridge, key. "" clears a value. Unknown
// keys are ignored, so an older firmware accepts a newer page.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PROFILE_VERSION 1
#define PROFILE_LINE_MAX 640

typedef struct {
    uint16_t version;
    char     owner[24];
    char     phone[24];
    char     link[96];
    uint8_t  bday_m, bday_d;   /* 0 = not set */
} profile_t;

typedef struct {
    char ssid[33];
    char pass[65];
    char bridge[96];
    char key[48];
} netcfg_t;

typedef enum { PL_NONE = 0, PL_QUERY, PL_SAVED, PL_ERROR } pl_result_t;

#define PL_CHANGED_PROFILE 1u
#define PL_CHANGED_NET     2u

void profile_init(profile_t *p);
bool profile_valid(profile_t *p);   /* a loaded blob is sane; terminates strings */
/* One line from the USB port. PL_NONE: not for us (a log line echo, garbage). PL_SAVED: *p / *net
 * updated, *changed says which. PL_ERROR: nothing changed, err names the bad key ("json" for a
 * malformed line). */
pl_result_t profile_line(const char *line, profile_t *p, netcfg_t *net, unsigned *changed, char *err,
                         size_t errn);
/* "EDITH {...}" with every value but the password, which is reported as true/false. */
size_t profile_reply(const profile_t *p, const netcfg_t *net, const char *fw, char *out, size_t n);
bool   profile_birthday(const profile_t *p, int month, int day);

#ifdef __cplusplus
}
#endif
