// SPDX-License-Identifier: MIT
#include "pet.h"

#include <string.h>

#define ROBOT_NAME "Эдит"
/* default names of firmware 1.0/1.1 (one per species) and 1.2 (Джой), renamed by pet_rename_default() */
static const char *const OLD_DEFAULT_NAME[] = { "Бота", "Құлыншақ", "Барысжан", "Қыран", "Түлкішек", "Джой" };
#define OLD_DEFAULT_COUNT (int)(sizeof(OLD_DEFAULT_NAME) / sizeof(OLD_DEFAULT_NAME[0]))

static const char *const FACE_NAMES[PET_FACE_COUNT] = {
    "idle", "happy", "love", "surprised", "dizzy", "sad", "angry",
    "sleepy", "sleeping", "hungry", "sick", "eating",
};

void pet_init(pet_t *p)
{
    memset(p, 0, sizeof(*p));
    p->version = PET_SAVE_VERSION;
    strncpy(p->name, ROBOT_NAME, PET_NAME_LEN - 1);
}

bool pet_rename_default(pet_t *p)
{
    for (int i = 0; i < OLD_DEFAULT_COUNT; i++) {
        if (strcmp(p->name, OLD_DEFAULT_NAME[i]) == 0) {
            memset(p->name, 0, sizeof(p->name));
            strncpy(p->name, ROBOT_NAME, PET_NAME_LEN - 1);
            return true;
        }
    }
    return false;
}

bool pet_validate(pet_t *p)
{
    if (p->version != PET_SAVE_VERSION || p->species >= PET_SP_COUNT) return false;
    p->name[PET_NAME_LEN - 1] = '\0';
    return true;
}

/* Layout of the version 3 save (firmware 1.0.0). Never change: it describes data already in flash. */
typedef struct {
    uint16_t version;
    char     name[16];
    int64_t  born_at, created_at, last_tick, last_petted, asleep_since;
    int16_t  fullness, fun, energy, hygiene, health, bond;
    uint8_t  stage, form, poop;
    bool     sick, asleep, lights_off;
    uint16_t weight_g10, care_mistakes, snacks_today;
    uint32_t poop_timer_s, neglect_s, xp, coins, steps_total, games_won, rng;
    int32_t  day_index;
    uint32_t last_needs;
    int32_t  carry[6];
} pet_v3_t;

_Static_assert(sizeof(pet_v3_t) <= sizeof(pet_t), "a v3 save must fit a pet_t buffer");

size_t pet_save_v3_size(void) { return sizeof(pet_v3_t); }

bool pet_migrate_v3(pet_t *out, const void *blob, size_t len)
{
    pet_v3_t o;
    if (len != sizeof(o)) return false;
    memcpy(&o, blob, sizeof(o));
    if (o.version != 3) return false;
    pet_init(out);
    memset(out->name, 0, sizeof(out->name));
    memcpy(out->name, o.name, sizeof(o.name) - 1);
    return true;
}

const char *pet_face_name(pet_face_t f) { return (unsigned)f < PET_FACE_COUNT ? FACE_NAMES[f] : "idle"; }

bool pet_face_from_name(const char *name, pet_face_t *out)
{
    if (!name) return false;
    for (int i = 0; i < PET_FACE_COUNT; i++) {
        if (strcmp(name, FACE_NAMES[i]) == 0) {
            *out = (pet_face_t)i;
            return true;
        }
    }
    return false;
}

const char *pet_species_id(pet_species_t s)
{
    static const char *const N[PET_SP_COUNT] = { "camel", "foal", "snow_leopard", "eagle", "fox" };
    return (unsigned)s < PET_SP_COUNT ? N[s] : "camel";
}

const char *pet_species_name_kk(pet_species_t s)
{
    static const char *const N[PET_SP_COUNT] = { "Мейірімді", "Жүйрік", "Сабырлы", "Батыл", "Қу" };
    return (unsigned)s < PET_SP_COUNT ? N[s] : "?";
}
