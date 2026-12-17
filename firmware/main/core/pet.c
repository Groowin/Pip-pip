// SPDX-License-Identifier: MIT
#include "pet.h"

#include <string.h>

/* ---- tuning ---------------------------------------------------------------------------------- */
/* Rates are stat points (0..1000) per hour. A full belly lasts about 15 h awake, fun about 18 h:
 * a pet you check on in the morning, at lunch and in the evening stays happy. */
#define HATCH_AFTER_S          90
#define STEP_S                 60

#define FULL_DROP_AWAKE        60
#define FULL_DROP_ASLEEP       25
#define FUN_DROP_AWAKE         50
#define FUN_DROP_ASLEEP        8
#define FUN_DROP_SICK_EXTRA    40
#define ENERGY_DROP_AWAKE      45
#define ENERGY_GAIN_ASLEEP     160
#define HYG_DROP               25
#define HYG_DROP_PER_POOP      20
#define HEALTH_DROP_STARVING   80
#define HEALTH_DROP_DIRTY      35
#define HEALTH_DROP_SICK       25
#define HEALTH_REGEN           25
#define BOND_DROP              6       /* slowly fades without cuddles */

#define URGENT                 150     /* a stat under this is an urgent need */
#define LOW                    300     /* under this the need shows */
#define NEGLECT_LIMIT_S        (2 * 3600)
#define LONELY_AFTER_S         (8 * 3600)
#define POOP_MIN_S             (150 * 60)
#define POOP_MAX_S             (240 * 60)
#define CUDDLE_COOLDOWN_S      20
#define SNACKS_PER_DAY_OK      3

enum { C_FULL, C_FUN, C_ENERGY, C_HYG, C_HEALTH, C_BOND };

static const uint32_t STAGE_START_DAYS[PET_STAGE_COUNT] = { 0, 0, 1, 3, 7 };

/* ---- helpers --------------------------------------------------------------------------------- */
static int16_t clamp_stat(int32_t v)
{
    if (v < 0) return 0;
    if (v > PET_STAT_MAX) return PET_STAT_MAX;
    return (int16_t)v;
}

static void add(int16_t *stat, int32_t delta) { *stat = clamp_stat((int32_t)*stat + delta); }

static uint32_t rnd(pet_t *p)
{
    uint32_t x = p->rng ? p->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    p->rng = x;
    return x;
}

static uint32_t rnd_range(pet_t *p, uint32_t lo, uint32_t hi) { return lo + rnd(p) % (hi - lo + 1); }

/* Apply rate (points/hour, signed) over dt seconds with a carried remainder, so slow rates still
 * move the stat even when stepping one minute at a time. */
static void apply_rate(pet_t *p, int idx, int16_t *stat, int32_t rate_per_h, int32_t dt)
{
    int32_t acc = p->carry[idx] + rate_per_h * dt;
    int32_t whole = acc / 3600;
    p->carry[idx] = acc - whole * 3600;
    add(stat, whole);
}

static bool is_night(int hour) { return hour >= 22 || (hour >= 0 && hour < 7); }

static int hour_at(int local_hour_now, int64_t now, int64_t t)
{
    if (local_hour_now < 0) return -1;
    int64_t diff_h = (now - t) / 3600;           /* hours in the past */
    int h = (int)((local_hour_now - (diff_h % 24) + 48) % 24);
    return h;
}

static uint32_t stage_mult_pct(const pet_t *p)
{
    /* Babies get hungry and tired faster, like real ones. */
    switch (p->stage) {
    case PET_STAGE_BABY:  return 130;
    case PET_STAGE_CHILD: return 115;
    default:              return 100;
    }
}

static void fall_asleep(pet_t *p, int64_t t)
{
    if (p->asleep) return;
    p->asleep = true;
    p->asleep_since = t;
}

static void wake_up(pet_t *p)
{
    p->asleep = false;
    p->asleep_since = 0;
    p->lights_off = false;
}

static void update_stage(pet_t *p, int64_t t)
{
    if (p->stage == PET_STAGE_EGG) return;
    uint32_t days = pet_age_days(p, t);
    pet_stage_t s = PET_STAGE_BABY;
    for (int i = PET_STAGE_BABY; i < PET_STAGE_COUNT; i++) {
        if (days >= STAGE_START_DAYS[i]) s = (pet_stage_t)i;
    }
    if (s != p->stage) {
        p->stage = (uint8_t)s;
        if (s >= PET_STAGE_TEEN && p->form == PET_FORM_NONE) {
            if (p->care_mistakes <= 2 && p->bond >= 600) p->form = PET_FORM_STAR;
            else if (p->care_mistakes >= 8) p->form = PET_FORM_RASCAL;
            else p->form = PET_FORM_CLASSIC;
        }
        p->weight_g10 += 40;   /* growth spurt */
    }
}

static bool urgent_need(const pet_t *p)
{
    return p->fullness < URGENT || p->hygiene < URGENT || p->poop >= 3 || p->sick ||
           (!p->asleep && p->energy < 100) || p->fun < URGENT;
}

/* One simulation step of dt seconds ending at time t. */
static void step(pet_t *p, int64_t t, int32_t dt, int hour)
{
    if (p->stage == PET_STAGE_EGG) {
        if (t - p->created_at >= HATCH_AFTER_S) {
            p->stage = PET_STAGE_BABY;
            p->born_at = t;
            p->last_petted = t;
        }
        return;
    }

    const int32_t m = (int32_t)stage_mult_pct(p);
    if (p->asleep) {
        apply_rate(p, C_FULL, &p->fullness, -FULL_DROP_ASLEEP * m / 100, dt);
        apply_rate(p, C_FUN, &p->fun, -FUN_DROP_ASLEEP, dt);
        apply_rate(p, C_ENERGY, &p->energy, ENERGY_GAIN_ASLEEP, dt);
    } else {
        apply_rate(p, C_FULL, &p->fullness, -FULL_DROP_AWAKE * m / 100, dt);
        apply_rate(p, C_FUN, &p->fun, -(FUN_DROP_AWAKE + (p->sick ? FUN_DROP_SICK_EXTRA : 0)), dt);
        apply_rate(p, C_ENERGY, &p->energy, -ENERGY_DROP_AWAKE * m / 100, dt);
    }
    apply_rate(p, C_HYG, &p->hygiene, -(HYG_DROP + HYG_DROP_PER_POOP * p->poop), dt);

    int32_t dh = 0;
    if (p->fullness == 0) dh -= HEALTH_DROP_STARVING;
    if (p->hygiene < URGENT || p->poop >= 3) dh -= HEALTH_DROP_DIRTY;
    if (p->sick) dh -= HEALTH_DROP_SICK;
    if (dh == 0 && p->fullness > LOW) dh = HEALTH_REGEN;
    apply_rate(p, C_HEALTH, &p->health, dh, dt);
    if (p->health < 1) p->health = 1;            /* Bota never dies: it waits for you, very weak */

    if (t - p->last_petted > LONELY_AFTER_S) apply_rate(p, C_BOND, &p->bond, -BOND_DROP, dt);

    /* Getting sick: weak health, or a dirty home, gives a small chance every minute. */
    if (!p->sick) {
        uint32_t chance = 0;                     /* per 10000 per minute */
        if (p->health < 300) chance += 60;
        if (p->poop >= 3) chance += 25;
        if (p->hygiene < URGENT) chance += 15;
        if (chance && rnd(p) % 10000 < chance * (uint32_t)dt / 60) p->sick = true;
    }

    /* Poop while awake. */
    if (!p->asleep) {
        if (p->poop_timer_s <= (uint32_t)dt) {
            if (p->poop < PET_MAX_POOP) p->poop++;
            p->poop_timer_s = rnd_range(p, POOP_MIN_S, POOP_MAX_S);
        } else {
            p->poop_timer_s -= (uint32_t)dt;
        }
    }

    /* Sleep rhythm. */
    if (!p->asleep) {
        if (p->energy == 0 || (is_night(hour) && p->energy < 600)) fall_asleep(p, t);
    } else {
        bool rested = p->energy >= PET_STAT_MAX;
        bool day = hour < 0 || !is_night(hour);
        if (rested && day) wake_up(p);
        else if (p->energy >= 900 && day && hour >= 9) wake_up(p);
    }

    /* Neglect turns into a care mistake (shapes what Bota grows into). */
    if (urgent_need(p)) {
        p->neglect_s += (uint32_t)dt;
        if (p->neglect_s >= NEGLECT_LIMIT_S) {
            p->care_mistakes++;
            p->neglect_s = 0;
        }
    } else {
        p->neglect_s = 0;
    }

    update_stage(p, t);
}

/* ---- public ---------------------------------------------------------------------------------- */
void pet_init(pet_t *p, int64_t now, uint32_t seed)
{
    memset(p, 0, sizeof(*p));
    p->version = PET_SAVE_VERSION;
    strncpy(p->name, "Бота", PET_NAME_LEN - 1);
    p->created_at = now;
    p->last_tick = now;
    p->fullness = 800;
    p->fun = 800;
    p->energy = 900;
    p->hygiene = 1000;
    p->health = 1000;
    p->bond = 300;
    p->stage = PET_STAGE_EGG;
    p->form = PET_FORM_NONE;
    p->weight_g10 = 30;
    p->rng = seed ? seed : 0x1234567u;
    p->poop_timer_s = POOP_MIN_S;
    p->coins = 20;
    p->day_index = (int32_t)(now / 86400);
}

uint32_t pet_tick(pet_t *p, int64_t now, int local_hour)
{
    if (now <= p->last_tick) return 0;
    if (now - p->last_tick > PET_MAX_CATCHUP_S) p->last_tick = now - PET_MAX_CATCHUP_S;
    while (now - p->last_tick >= STEP_S) {
        int64_t t = p->last_tick + STEP_S;
        step(p, t, STEP_S, hour_at(local_hour, now, t));
        p->last_tick = t;
    }

    int32_t day = (int32_t)(now / 86400);
    if (day != p->day_index) {
        p->day_index = day;
        p->snacks_today = 0;
    }

    uint32_t needs = pet_needs(p);
    uint32_t fresh = needs & ~p->last_needs;
    p->last_needs = needs;
    return fresh;
}

pet_result_t pet_feed(pet_t *p, pet_food_t food, int64_t now)
{
    (void)now;
    if (p->stage == PET_STAGE_EGG) return PET_REFUSED_EGG;
    if (p->asleep) return PET_REFUSED_ASLEEP;
    switch (food) {
    case PET_FOOD_MEAL:
        if (p->fullness >= 900) return PET_REFUSED_FULL;
        add(&p->fullness, 320);
        add(&p->fun, 20);
        p->weight_g10 += 2;
        /* digestion: a meal brings the next poop closer */
        p->poop_timer_s = p->poop_timer_s > 1800 ? p->poop_timer_s - 1800 : 60;
        break;
    case PET_FOOD_SNACK:
        if (p->fullness >= 980) return PET_REFUSED_FULL;
        add(&p->fullness, 90);
        add(&p->fun, 140);
        p->weight_g10 += 3;
        p->snacks_today++;
        if (p->snacks_today > SNACKS_PER_DAY_OK) add(&p->health, -60);
        break;
    case PET_FOOD_FRUIT:
        if (p->fullness >= 950) return PET_REFUSED_FULL;
        if (p->coins < 3) return PET_NO_COINS;
        p->coins -= 3;
        add(&p->fullness, 180);
        add(&p->health, 80);
        add(&p->fun, 40);
        p->weight_g10 += 1;
        break;
    }
    p->xp += 2;
    return PET_OK;
}

pet_result_t pet_clean(pet_t *p, int64_t now)
{
    (void)now;
    if (p->stage == PET_STAGE_EGG) return PET_REFUSED_EGG;
    if (p->poop == 0 && p->hygiene >= 900) return PET_NOTHING_TO_DO;
    p->poop = 0;
    p->hygiene = PET_STAT_MAX;
    add(&p->fun, 30);
    p->xp += 2;
    return PET_OK;
}

pet_result_t pet_medicine(pet_t *p, int64_t now)
{
    (void)now;
    if (p->stage == PET_STAGE_EGG) return PET_REFUSED_EGG;
    if (!p->sick && p->health >= 700) return PET_REFUSED_NOT_SICK;
    p->sick = false;
    add(&p->health, 350);
    add(&p->fun, -80);                            /* medicine tastes bad */
    p->xp += 3;
    return PET_OK;
}

pet_result_t pet_sleep(pet_t *p, int64_t now)
{
    if (p->stage == PET_STAGE_EGG) return PET_REFUSED_EGG;
    if (p->asleep) return PET_NOTHING_TO_DO;
    p->lights_off = true;
    fall_asleep(p, now);
    return PET_OK;
}

pet_result_t pet_wake(pet_t *p, int64_t now)
{
    (void)now;
    if (!p->asleep) return PET_NOTHING_TO_DO;
    /* Woken early: grumpy if it barely slept. */
    if (p->energy < 400) add(&p->fun, -60);
    wake_up(p);
    return PET_OK;
}

pet_result_t pet_cuddle(pet_t *p, int64_t now)
{
    if (p->stage == PET_STAGE_EGG) return PET_REFUSED_EGG;
    if (now - p->last_petted < CUDDLE_COOLDOWN_S) {
        p->last_petted = now;
        return PET_NOTHING_TO_DO;
    }
    p->last_petted = now;
    add(&p->bond, 25);
    add(&p->fun, 35);
    p->xp += 1;
    return PET_OK;
}

pet_result_t pet_can_play(const pet_t *p)
{
    if (p->stage == PET_STAGE_EGG) return PET_REFUSED_EGG;
    if (p->asleep) return PET_REFUSED_ASLEEP;
    if (p->energy < 120) return PET_REFUSED_TIRED;
    return PET_OK;
}

pet_result_t pet_play_result(pet_t *p, int64_t now, int score, bool won)
{
    (void)now;
    pet_result_t r = pet_can_play(p);
    if (r != PET_OK) return r;
    if (score < 0) score = 0;
    add(&p->fun, 120 + (won ? 120 : 0));
    add(&p->energy, -90);
    add(&p->fullness, -40);
    add(&p->bond, won ? 20 : 10);
    if (p->weight_g10 > 30) p->weight_g10 -= 1;   /* exercise */
    uint32_t c = (uint32_t)score / 10 + (won ? 5 : 1);
    if (c > 30) c = 30;
    p->coins += c;
    p->xp += 5 + (won ? 5 : 0);
    if (won) p->games_won++;
    return PET_OK;
}

void pet_add_steps(pet_t *p, uint32_t steps)
{
    if (p->stage == PET_STAGE_EGG || steps == 0) return;
    uint32_t before = p->steps_total / 100;
    p->steps_total += steps;
    uint32_t hundreds = p->steps_total / 100 - before;
    if (hundreds) {
        add(&p->fun, (int32_t)(hundreds * 15));
        add(&p->bond, (int32_t)(hundreds * 3));
        p->coins += hundreds;
        p->xp += hundreds;
    }
}

void pet_rough_handling(pet_t *p, int64_t now)
{
    (void)now;
    if (p->stage == PET_STAGE_EGG) return;
    add(&p->fun, -40);
    if (p->asleep) {
        add(&p->fun, -60);
        wake_up(p);
    }
}

uint32_t pet_needs(const pet_t *p)
{
    if (p->stage == PET_STAGE_EGG) return 0;
    uint32_t n = 0;
    if (p->fullness < LOW) n |= PET_NEED_FOOD;
    if (p->fun < LOW && !p->asleep) n |= PET_NEED_FUN;
    if (p->energy < 200 && !p->asleep) n |= PET_NEED_SLEEP;
    if (p->poop > 0 || p->hygiene < LOW) n |= PET_NEED_CLEAN;
    if (p->sick) n |= PET_NEED_MEDICINE;
    if (p->bond < 150) n |= PET_NEED_LOVE;
    return n;
}

pet_face_t pet_face(const pet_t *p)
{
    if (p->stage == PET_STAGE_EGG) return PET_FACE_IDLE;
    if (p->asleep) return PET_FACE_SLEEPING;
    if (p->sick || p->health < 250) return PET_FACE_SICK;
    if (p->fullness < URGENT) return PET_FACE_HUNGRY;
    if (p->energy < 200) return PET_FACE_SLEEPY;
    if (p->fun < URGENT || p->poop >= 3) return PET_FACE_SAD;
    if (p->fullness < LOW) return PET_FACE_HUNGRY;
    if (p->fun < LOW || p->hygiene < LOW) return PET_FACE_SAD;
    if (p->fun > 800 && p->bond > 700) return PET_FACE_LOVE;
    if (p->fun > 650) return PET_FACE_HAPPY;
    return PET_FACE_IDLE;
}

pet_stage_t pet_stage(const pet_t *p) { return (pet_stage_t)p->stage; }

uint32_t pet_age_days(const pet_t *p, int64_t now)
{
    if (p->born_at == 0 || now <= p->born_at) return 0;
    return (uint32_t)((now - p->born_at) / 86400);
}

uint32_t pet_level(const pet_t *p)
{
    /* level n needs 25*n*(n+1)/2 xp: 25, 75, 150, 250, ... */
    uint32_t lvl = 1;
    while (25u * lvl * (lvl + 1) / 2 <= p->xp && lvl < 99) lvl++;
    return lvl;
}

int pet_percent(int16_t stat) { return (stat + 5) / 10; }

bool pet_is_egg(const pet_t *p) { return p->stage == PET_STAGE_EGG; }

int64_t pet_hatch_at(const pet_t *p) { return p->created_at + HATCH_AFTER_S; }

static const char *const FACE_NAMES[PET_FACE_COUNT] = {
    "idle", "happy", "love", "surprised", "dizzy", "sad", "angry",
    "sleepy", "sleeping", "hungry", "sick", "eating",
};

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

const char *pet_stage_name_kk(pet_stage_t s)
{
    static const char *const N[PET_STAGE_COUNT] = { "Жұмыртқа", "Ботақан", "Бота", "Тайлақ", "Түйе" };
    return (unsigned)s < PET_STAGE_COUNT ? N[s] : "?";
}

const char *pet_form_name_kk(pet_form_t f)
{
    static const char *const N[PET_FORM_COUNT] = { "", "Жұлдыз", "Классик", "Бұзық" };
    return (unsigned)f < PET_FORM_COUNT ? N[f] : "";
}

bool pet_validate(pet_t *p)
{
    if (p->version != PET_SAVE_VERSION) return false;
    if (p->stage >= PET_STAGE_COUNT || p->form >= PET_FORM_COUNT) return false;
    p->name[PET_NAME_LEN - 1] = '\0';
    p->fullness = clamp_stat(p->fullness);
    p->fun = clamp_stat(p->fun);
    p->energy = clamp_stat(p->energy);
    p->hygiene = clamp_stat(p->hygiene);
    p->health = clamp_stat(p->health);
    p->bond = clamp_stat(p->bond);
    if (p->poop > PET_MAX_POOP) p->poop = PET_MAX_POOP;
    return true;
}

void pet_time_shift(pet_t *p, int64_t delta)
{
    if (p->born_at) p->born_at += delta;
    if (p->created_at) p->created_at += delta;
    if (p->last_tick) p->last_tick += delta;
    if (p->last_petted) p->last_petted += delta;
    if (p->asleep_since) p->asleep_since += delta;
}
