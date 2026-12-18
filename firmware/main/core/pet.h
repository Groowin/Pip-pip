// SPDX-License-Identifier: MIT
// Bota: the pet simulation. Pure C, no ESP-IDF or LVGL: it builds on the device, in the PC simulator
// and in the host unit tests (tests/test_pet.c).
//
// Time is wall-clock seconds (UNIX epoch). pet_tick() catches up on whatever time passed, so the pet
// keeps living while the device is off (the RTC keeps time), capped at PET_MAX_CATCHUP_S.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PET_SAVE_VERSION   4
#define PET_STAT_MAX       1000          /* stats are 0..1000 internally (0.1 % steps), UI shows /10 */
#define PET_MAX_POOP       4
#define PET_MAX_CATCHUP_S  (36 * 3600)   /* longer gaps are treated as 36 h */
#define PET_NAME_LEN       24            /* UTF-8 bytes incl. NUL (Cyrillic = 2 bytes) */

typedef enum {
    PET_STAGE_EGG = 0,
    PET_STAGE_BABY,      /* 0 .. 1 day */
    PET_STAGE_CHILD,     /* 1 .. 3 days */
    PET_STAGE_TEEN,      /* 3 .. 7 days */
    PET_STAGE_ADULT,     /* 7 days + */
    PET_STAGE_COUNT,
} pet_stage_t;

/* Chosen when the pet becomes a teen, from how well it was cared for. */
typedef enum {
    PET_FORM_NONE = 0,
    PET_FORM_STAR,       /* "Жұлдыз": great care, golden glow and a star on the forehead */
    PET_FORM_CLASSIC,    /* ordinary care */
    PET_FORM_RASCAL,     /* "Бұзық": many care mistakes, cheeky eyebrows */
    PET_FORM_COUNT,
} pet_form_t;

/* Edith's personality (enum names kept from the steppe-animal version: saves and the bridge use them).
 * It depends on what the owner did with the box before it opened (see pet_mark_t). */
typedef enum {
    PET_SP_CAMEL = 0,    /* Мейірімді: patient, gets hungry slower. Default when the box was left alone */
    PET_SP_FOAL,         /* Жүйрік: runner, steps count double. Box was rocked (picked up, carried) */
    PET_SP_LEOPARD,      /* Сабырлы: calm, tires slower. Box was kept face-down in the dark */
    PET_SP_EAGLE,        /* Батыл: brave, double coins from games. Box was tapped */
    PET_SP_FOX,          /* Қу: sly, more snacks without a tummy ache. Box was shaken */
    PET_SP_COUNT,
} pet_species_t;

typedef enum {
    PET_MARK_ROCK = 0,   /* picked up / carried around */
    PET_MARK_DARK,       /* turned face-down */
    PET_MARK_TAP,        /* tapped (screen or case) */
    PET_MARK_SHAKE,      /* shaken */
    PET_MARK_COUNT,
} pet_mark_t;

#define PET_MARKS_TO_CHOOSE 3  /* a mark needs this many hits to beat the default camel */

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

/* Needs: bit flags, the UI shows an attention icon and Bota calls out. */
enum {
    PET_NEED_FOOD     = 1u << 0,
    PET_NEED_FUN      = 1u << 1,
    PET_NEED_SLEEP    = 1u << 2,
    PET_NEED_CLEAN    = 1u << 3,   /* poop on the floor or very dirty */
    PET_NEED_MEDICINE = 1u << 4,
    PET_NEED_LOVE     = 1u << 5,   /* not petted for a long time */
};

typedef enum {
    PET_FOOD_MEAL = 0,   /* «Қуат»: a full charge, little fun */
    PET_FOOD_SNACK,      /* «Сыйлық»: fun, small charge, too many hurt health */
    PET_FOOD_FRUIT,      /* «Майлау» (3 coins): charge + health */
} pet_food_t;

/* Results of actions, for the UI to react (sound, face, text). */
typedef enum {
    PET_OK = 0,
    PET_REFUSED_FULL,     /* not hungry */
    PET_REFUSED_ASLEEP,   /* sleeping: wake it first */
    PET_REFUSED_TIRED,    /* too tired to play */
    PET_REFUSED_NOT_SICK, /* medicine without need */
    PET_REFUSED_EGG,      /* still an egg */
    PET_NOTHING_TO_DO,    /* e.g. clean when already clean */
    PET_NO_COINS,
} pet_result_t;

typedef struct {
    uint16_t version;
    char     name[PET_NAME_LEN];

    int64_t  born_at;         /* epoch s when hatched (0 while egg) */
    int64_t  created_at;      /* epoch s when the egg appeared */
    int64_t  last_tick;       /* epoch s of the last simulation step */
    int64_t  last_petted;     /* epoch s of the last cuddle */
    int64_t  asleep_since;    /* 0 when awake */

    int16_t  fullness;        /* 0..1000: 0 = starving */
    int16_t  fun;             /* 0..1000 */
    int16_t  energy;          /* 0..1000 */
    int16_t  hygiene;         /* 0..1000 */
    int16_t  health;          /* 0..1000 */
    int16_t  bond;            /* 0..1000: affection towards the owner, grows with care */

    uint8_t  stage;           /* pet_stage_t */
    uint8_t  form;            /* pet_form_t */
    uint8_t  poop;            /* 0..PET_MAX_POOP */
    uint8_t  species;         /* pet_species_t, decided at hatching */
    bool     legend;          /* reached its legendary form (Тұлпар, Самұрық ...) */
    uint8_t  egg_marks[PET_MARK_COUNT];
    bool     sick;
    bool     asleep;
    bool     lights_off;

    uint16_t weight_g10;      /* weight in 10 g units (bota grows heavier with age and snacks) */
    uint16_t care_mistakes;   /* need left unanswered too long */
    uint16_t snacks_today;
    uint32_t poop_timer_s;    /* seconds until the next poop */
    uint32_t neglect_s;       /* seconds with an open urgent need (counts toward a care mistake) */
    uint32_t xp;              /* from games and care, drives the level */
    uint32_t coins;           /* earned in games and with steps, spent on treats and toys */
    uint32_t steps_total;     /* walked together (IMU pedometer) */
    uint32_t games_won;
    uint32_t rng;             /* deterministic xorshift state, part of the save */
    int32_t  day_index;       /* local day number of snacks_today */
    uint32_t last_needs;      /* needs mask at the previous tick, for "new need" alerts */
    int32_t  carry[6];        /* fractional stat change, in 1/3600 units (rates are per hour) */
} pet_t;

/* Fresh egg. now = epoch s, seed = any entropy (0 is fine). */
void pet_init(pet_t *p, int64_t now, uint32_t seed);

/* Advance the simulation to now. Returns a PET_NEED_* mask of needs that became new since the last
 * call (for one-shot alerts). Safe to call often; does nothing if now <= last_tick. local_hour is the
 * owner's local hour 0..23 (night makes Bota sleepy), or -1 if the clock is not set. */
uint32_t pet_tick(pet_t *p, int64_t now, int local_hour);

/* Actions. */
pet_result_t pet_feed(pet_t *p, pet_food_t food, int64_t now);
pet_result_t pet_clean(pet_t *p, int64_t now);
pet_result_t pet_medicine(pet_t *p, int64_t now);
pet_result_t pet_sleep(pet_t *p, int64_t now);      /* lights off, goes to sleep */
pet_result_t pet_wake(pet_t *p, int64_t now);
pet_result_t pet_cuddle(pet_t *p, int64_t now);     /* long press / stroke */
pet_result_t pet_play_result(pet_t *p, int64_t now, int score, bool won); /* after a mini-game */
pet_result_t pet_can_play(const pet_t *p);
void         pet_add_steps(pet_t *p, uint32_t steps);
void         pet_rough_handling(pet_t *p, int64_t now); /* shaken hard */
void         pet_egg_mark(pet_t *p, pet_mark_t mark);    /* something happened to the egg */

/* Queries. */
uint32_t    pet_needs(const pet_t *p);
pet_face_t  pet_face(const pet_t *p);                 /* resting expression for the current state */
pet_stage_t pet_stage(const pet_t *p);
uint32_t    pet_age_days(const pet_t *p, int64_t now);
uint32_t    pet_level(const pet_t *p);
int         pet_percent(int16_t stat);                /* 0..100 for display */
bool        pet_is_egg(const pet_t *p);
int64_t     pet_hatch_at(const pet_t *p);

const char *pet_face_name(pet_face_t f);
bool        pet_face_from_name(const char *name, pet_face_t *out);
const char *pet_stage_name_kk(pet_stage_t s);          /* stages (Қорап, Жаңа дос ... Эдит) */
/* Species the egg leans to right now (what would hatch). */
pet_species_t pet_egg_leaning(const pet_t *p);
const char *pet_species_name_kk(pet_species_t s);
const char *pet_species_id(pet_species_t s);           /* "camel", "foal" ... for the AI bridge */
/* Name for what the pet is now: species stage name, or its legend name. */
const char *pet_title_kk(const pet_t *p);
const char *pet_legend_name_kk(pet_species_t s);
/* Saves from firmware 1.0-1.2 carry an old default name ("Бота", ..., "Джой"): rename it to "Эдит".
 * Returns true when the name changed. */
bool pet_rename_default(pet_t *p);
/* How to reach the legendary form, one short Kazakh sentence. */
const char *pet_legend_hint_kk(pet_species_t s);
bool        pet_legend_ready(const pet_t *p);           /* adult and the condition is met */
const char *pet_form_name_kk(pet_form_t f);

/* Save blob helpers: validate after loading from flash. */
bool pet_validate(pet_t *p);
/* Saves from firmware 1.0.0 (version 3, before the steppe friends): that pet was always a camel. */
size_t pet_save_v3_size(void);
bool   pet_migrate_v3(pet_t *out, const void *blob, size_t len);

/* The wall clock was corrected by `delta` seconds (first SNTP sync after a boot without RTC time):
 * move every stored timestamp so the correction does not count as time that passed. */
void pet_time_shift(pet_t *p, int64_t delta);

#ifdef __cplusplus
}
#endif
