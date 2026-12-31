// SPDX-License-Identifier: MIT
// Who Edith is: her name, her character (the colour of her eyes, how the AI talks) and the faces she can make.
// Up to version 2.3 she was also a pet to feed and look after; that is gone, but its save stays readable, so a
// name and a character chosen then are kept. Pure C, host-tested.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_SAVE_VERSION   4
#define PET_NAME_LEN       24            /* UTF-8 bytes incl. NUL (Cyrillic = 2 bytes) */

/* The enum names are from the steppe-animal version: saves, the bridge and the app use them. */
typedef enum {
    PET_SP_CAMEL = 0,    /* Мейірімді: kind */
    PET_SP_FOAL,         /* Жүйрік: sporty */
    PET_SP_LEOPARD,      /* Сабырлы: calm */
    PET_SP_EAGLE,        /* Батыл: brave */
    PET_SP_FOX,          /* Қу: witty */
    PET_SP_COUNT,
} pet_species_t;

/* What the face shows. Shared with the bridge (keep in sync with bridge/brain.py FACES). */
typedef enum {
    PET_FACE_IDLE = 0,
    PET_FACE_HAPPY,
    PET_FACE_LOVE,
    PET_FACE_SURPRISED,
    PET_FACE_DIZZY,
    PET_FACE_SAD,
    PET_FACE_ANGRY,
    PET_FACE_SLEEPY,
    PET_FACE_SLEEPING,
    PET_FACE_HUNGRY,
    PET_FACE_SICK,
    PET_FACE_EATING,
    PET_FACE_COUNT,
} pet_face_t;

/* The save, as version 1.1 to 2.3 wrote it. Only version, name and species still mean something. Never change
 * the layout: it describes data already in flash. */
typedef struct {
    uint16_t version;
    char     name[PET_NAME_LEN];
    int64_t  old_times[5];
    int16_t  old_stats[6];
    uint8_t  old_state[3];
    uint8_t  species;         /* pet_species_t */
    uint8_t  old_flags[8];
    uint16_t old_counts[3];
    uint32_t old_totals[7];
    int32_t  old_day;
    uint32_t old_needs;
    int32_t  old_carry[6];
} pet_t;
_Static_assert(sizeof(pet_t) == 168 && offsetof(pet_t, species) == 87, "pet_t: the save must stay readable");

void pet_init(pet_t *p);
/* After loading from flash; false when it is not a save of this version. */
bool pet_validate(pet_t *p);
/* Saves from firmware 1.0.0 (version 3): only the name is worth keeping. */
size_t pet_save_v3_size(void);
bool   pet_migrate_v3(pet_t *out, const void *blob, size_t len);
/* Saves from firmware 1.0-1.2 carry an old default name ("Бота", ..., "Джой"): rename it to "Эдит".
 * Returns true when the name changed. */
bool pet_rename_default(pet_t *p);

const char *pet_face_name(pet_face_t f);
bool        pet_face_from_name(const char *name, pet_face_t *out);
const char *pet_species_id(pet_species_t s);           /* "camel", "foal" ... for the AI */
const char *pet_species_name_kk(pet_species_t s);

#ifdef __cplusplus
}
#endif
