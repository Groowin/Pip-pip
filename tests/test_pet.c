// SPDX-License-Identifier: MIT
// Host unit tests for the pet simulation. Build and run: make -C tests
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pet.h"

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        checks++;                                                                              \
        if (!(cond)) {                                                                         \
            failures++;                                                                        \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);           \
        }                                                                                      \
    } while (0)

#define T0 1765000000LL   /* some epoch second */
#define H 3600

static pet_t hatched(void)
{
    pet_t p;
    pet_init(&p, T0, 42);
    pet_tick(&p, T0 + 120, 12);
    return p;
}

static void test_egg_hatches(void)
{
    pet_t p;
    pet_init(&p, T0, 1);
    CHECK(pet_is_egg(&p));
    CHECK(pet_feed(&p, PET_FOOD_MEAL, T0) == PET_REFUSED_EGG);
    pet_tick(&p, T0 + 30, 12);
    CHECK(pet_is_egg(&p));
    pet_tick(&p, T0 + 120, 12);
    CHECK(!pet_is_egg(&p));
    CHECK(pet_stage(&p) == PET_STAGE_BABY);
    CHECK(p.born_at > 0);
}

static void test_stats_decay_and_feed(void)
{
    pet_t p = hatched();
    int16_t full0 = p.fullness;
    pet_tick(&p, T0 + 120 + 3 * H, 12);
    CHECK(p.fullness < full0);
    /* baby: 60*1.3 = 78/h, over 3 h about 234 points */
    CHECK(full0 - p.fullness > 200 && full0 - p.fullness < 270);

    int16_t before = p.fullness;
    CHECK(pet_feed(&p, PET_FOOD_MEAL, p.last_tick) == PET_OK);
    CHECK(p.fullness == before + 320 || p.fullness == PET_STAT_MAX);
    p.fullness = 950;
    CHECK(pet_feed(&p, PET_FOOD_MEAL, p.last_tick) == PET_REFUSED_FULL);
}

static void test_slow_rates_accumulate(void)
{
    /* A rate under 60/h must still move when stepping minute by minute. */
    pet_t p = hatched();
    p.last_petted = p.last_tick - 9 * H;     /* lonely: bond drops at 6/h */
    int16_t bond0 = p.bond;
    int64_t t = p.last_tick;
    for (int i = 0; i < 120; i++) {
        t += 60;
        pet_tick(&p, t, 12);
    }
    CHECK(p.bond == bond0 - 12);
}

static void test_poop_and_clean(void)
{
    pet_t p = hatched();
    pet_tick(&p, T0 + 120 + 5 * H, 12);
    CHECK(p.poop >= 1);
    CHECK(pet_needs(&p) & PET_NEED_CLEAN);
    CHECK(pet_clean(&p, p.last_tick) == PET_OK);
    CHECK(p.poop == 0 && p.hygiene == PET_STAT_MAX);
    CHECK(pet_clean(&p, p.last_tick) == PET_NOTHING_TO_DO);
}

static void test_sleep_cycle(void)
{
    pet_t p = hatched();
    CHECK(pet_sleep(&p, p.last_tick) == PET_OK);
    CHECK(p.asleep && p.lights_off);
    CHECK(pet_face(&p) == PET_FACE_SLEEPING);
    CHECK(pet_feed(&p, PET_FOOD_MEAL, p.last_tick) == PET_REFUSED_ASLEEP);
    p.energy = 300;
    pet_tick(&p, p.last_tick + 5 * H, 14);   /* daytime: 300 + 5*160 > 1000 -> wakes */
    CHECK(!p.asleep);
}

static void test_night_makes_sleepy(void)
{
    pet_t p = hatched();
    p.energy = 500;
    pet_tick(&p, p.last_tick + 120, 23);
    CHECK(p.asleep);
}

static void test_never_dies(void)
{
    pet_t p = hatched();
    pet_tick(&p, T0 + 200 * H, 12);           /* catch-up is capped, then another big gap */
    pet_tick(&p, T0 + 400 * H, 12);
    CHECK(p.health >= 1);
    CHECK(p.fullness == 0);
    CHECK(pet_face(&p) == PET_FACE_SICK || pet_face(&p) == PET_FACE_HUNGRY ||
          pet_face(&p) == PET_FACE_SLEEPING);
    CHECK(p.care_mistakes > 0);
}

static void test_medicine(void)
{
    pet_t p = hatched();
    CHECK(pet_medicine(&p, p.last_tick) == PET_REFUSED_NOT_SICK);
    p.sick = true;
    p.health = 200;
    CHECK(pet_needs(&p) & PET_NEED_MEDICINE);
    CHECK(pet_medicine(&p, p.last_tick) == PET_OK);
    CHECK(!p.sick && p.health == 550);
}

static void test_snacks_limit(void)
{
    pet_t p = hatched();
    p.fullness = 100;
    int16_t h0 = p.health;
    for (int i = 0; i < 3; i++) CHECK(pet_feed(&p, PET_FOOD_SNACK, p.last_tick) == PET_OK);
    CHECK(p.health == h0);
    CHECK(pet_feed(&p, PET_FOOD_SNACK, p.last_tick) == PET_OK);
    CHECK(p.health == h0 - 60);
}

static void test_games_and_coins(void)
{
    pet_t p = hatched();
    uint32_t c0 = p.coins;
    CHECK(pet_play_result(&p, p.last_tick, 120, true) == PET_OK);
    CHECK(p.coins == c0 + 12 + 5);
    CHECK(p.games_won == 1);
    p.energy = 50;
    CHECK(pet_can_play(&p) == PET_REFUSED_TIRED);
    p.coins = 2;
    p.fullness = 100;
    CHECK(pet_feed(&p, PET_FOOD_FRUIT, p.last_tick) == PET_NO_COINS);
}

static void test_steps(void)
{
    pet_t p = hatched();
    uint32_t c0 = p.coins;
    pet_add_steps(&p, 250);
    CHECK(p.steps_total == 250);
    CHECK(p.coins == c0 + 2);
    pet_add_steps(&p, 60);                    /* crosses 300 */
    CHECK(p.coins == c0 + 3);
}

static void test_cuddle_cooldown(void)
{
    pet_t p = hatched();
    int64_t t = p.last_tick + 100;
    int16_t b0 = p.bond;
    CHECK(pet_cuddle(&p, t) == PET_OK);
    CHECK(pet_cuddle(&p, t + 5) == PET_NOTHING_TO_DO);
    CHECK(p.bond == b0 + 25);
}

static void test_growth_and_form(void)
{
    pet_t p = hatched();
    /* Keep it perfectly cared for, day by day, for 8 days. */
    int64_t t = p.last_tick;
    for (int h = 0; h < 8 * 24; h++) {
        t += H;
        pet_tick(&p, t, (int)((h + 12) % 24));
        p.fullness = p.fun = p.hygiene = p.health = 900;
        p.energy = 800;
        p.poop = 0;
        p.sick = false;
        p.bond = 900;
        p.last_petted = t;
    }
    CHECK(pet_stage(&p) == PET_STAGE_ADULT);
    CHECK(p.form == PET_FORM_STAR);

    pet_t q = hatched();
    q.care_mistakes = 12;
    q.born_at -= 4 * 86400;
    pet_tick(&q, q.last_tick + 120, 12);
    CHECK(pet_stage(&q) == PET_STAGE_TEEN);
    CHECK(q.form == PET_FORM_RASCAL);
}

static void test_new_need_alerts_fire_once(void)
{
    pet_t p = hatched();
    p.fullness = 310;
    int64_t t = p.last_tick;
    int fired = 0;
    for (int i = 0; i < 30; i++) {
        t += 60;
        if (pet_tick(&p, t, 12) & PET_NEED_FOOD) fired++;
    }
    CHECK(fired == 1);
}

static void test_face_names_roundtrip(void)
{
    for (int i = 0; i < PET_FACE_COUNT; i++) {
        pet_face_t f;
        CHECK(pet_face_from_name(pet_face_name((pet_face_t)i), &f) && f == (pet_face_t)i);
    }
    pet_face_t f;
    CHECK(!pet_face_from_name("nope", &f));
}

static void test_validate(void)
{
    pet_t p = hatched();
    p.fun = 5000;
    p.poop = 99;
    CHECK(pet_validate(&p));
    CHECK(p.fun == PET_STAT_MAX && p.poop == PET_MAX_POOP);
    p.version = 1;
    CHECK(!pet_validate(&p));
}

static void test_levels(void)
{
    pet_t p = hatched();
    p.xp = 0;
    CHECK(pet_level(&p) == 1);
    p.xp = 25;
    CHECK(pet_level(&p) == 2);
    p.xp = 74;
    CHECK(pet_level(&p) == 2);
    p.xp = 75;
    CHECK(pet_level(&p) == 3);
}

static void test_time_shift(void)
{
    pet_t p;
    const int64_t t0 = 1000;
    pet_init(&p, t0, 7);
    pet_tick(&p, t0 + 200, 12); /* hatched */
    CHECK(p.stage == PET_STAGE_BABY);
    const uint16_t full = p.fullness;
    /* clock corrected by +30 days: after the shift a tick at the new "now" must not age the pet */
    const int64_t d = 30LL * 86400;
    pet_time_shift(&p, d);
    pet_tick(&p, t0 + 200 + d, 12);
    CHECK(p.fullness == full);
    CHECK(pet_age_days(&p, t0 + 200 + d) == 0);
    CHECK(p.asleep_since == 0);
}

int main(void)
{
    test_egg_hatches();
    test_stats_decay_and_feed();
    test_slow_rates_accumulate();
    test_poop_and_clean();
    test_sleep_cycle();
    test_night_makes_sleepy();
    test_never_dies();
    test_medicine();
    test_snacks_limit();
    test_games_and_coins();
    test_steps();
    test_cuddle_cooldown();
    test_growth_and_form();
    test_new_need_alerts_fire_once();
    test_face_names_roundtrip();
    test_validate();
    test_levels();
    test_time_shift();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
