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
    p.species = PET_SP_FOX;   /* base rates (the camel gets hungry slower) */
    int16_t full0 = p.fullness;
    pet_tick(&p, T0 + 120 + 3 * H, 12);
    CHECK(p.fullness < full0);
    /* baby: 60*1.3 = 78/h, over 3 h about 234 points */
    CHECK(full0 - p.fullness > 200 && full0 - p.fullness < 270);

    pet_t c = hatched();
    CHECK(c.species == PET_SP_CAMEL);
    full0 = c.fullness;
    pet_tick(&c, T0 + 120 + 3 * H, 12);
    CHECK(full0 - c.fullness > 150 && full0 - c.fullness < 200); /* 75 % */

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

static pet_t egg_with(pet_mark_t m, int n)
{
    pet_t p;
    pet_init(&p, T0, 9);
    for (int i = 0; i < n; i++) pet_egg_mark(&p, m);
    return p;
}

static void test_egg_secret_decides_species(void)
{
    pet_t p = egg_with(PET_MARK_ROCK, 2);
    CHECK(pet_egg_leaning(&p) == PET_SP_CAMEL);      /* not enough: default */
    pet_egg_mark(&p, PET_MARK_ROCK);
    CHECK(pet_egg_leaning(&p) == PET_SP_FOAL);
    pet_tick(&p, T0 + 120, 12);
    CHECK(p.species == PET_SP_FOAL && strcmp(p.name, "Эдит") == 0);   /* hatching no longer renames */
    CHECK(strcmp(pet_title_kk(&p), "Бөпе-бот") == 0);
    CHECK(strcmp(pet_species_name_kk(PET_SP_FOAL), "Жүйрік") == 0);
    pet_egg_mark(&p, PET_MARK_SHAKE);                 /* hatched: marks no longer count */
    CHECK(p.egg_marks[PET_MARK_SHAKE] == 0);

    p = egg_with(PET_MARK_DARK, 5);
    pet_egg_mark(&p, PET_MARK_TAP);
    CHECK(pet_egg_leaning(&p) == PET_SP_LEOPARD);
    p = egg_with(PET_MARK_TAP, 4);
    CHECK(pet_egg_leaning(&p) == PET_SP_EAGLE);
    p = egg_with(PET_MARK_SHAKE, 3);
    for (int i = 0; i < 3; i++) pet_egg_mark(&p, PET_MARK_ROCK); /* tie: earlier mark wins */
    CHECK(pet_egg_leaning(&p) == PET_SP_FOAL);
    pet_egg_mark(&p, PET_MARK_SHAKE);
    CHECK(pet_egg_leaning(&p) == PET_SP_FOX);
    pet_tick(&p, T0 + 120, 12);
    CHECK(strlen(p.name) < PET_NAME_LEN && strcmp(p.name, "Эдит") == 0);
    CHECK(strcmp(pet_title_kk(&p), "Бөпе-бот") == 0);
}

static void test_species_traits(void)
{
    pet_t a = hatched(), b = hatched();
    b.species = PET_SP_FOAL;
    pet_add_steps(&a, 1000);
    pet_add_steps(&b, 1000);
    CHECK(b.coins - 20 == 2 * (a.coins - 20));

    pet_t e = hatched(), c = hatched();
    e.species = PET_SP_EAGLE;
    pet_play_result(&e, T0 + 200, 100, true);
    pet_play_result(&c, T0 + 200, 100, true);
    CHECK(e.coins - 20 == 2 * (c.coins - 20));

    pet_t f = hatched();
    f.species = PET_SP_FOX;
    for (int i = 0; i < 5; i++) {
        f.fullness = 100;
        pet_feed(&f, PET_FOOD_SNACK, T0 + 200);
    }
    CHECK(f.health == PET_STAT_MAX);                  /* fox: 5 snacks are fine */
}

static void test_robot_names(void)
{
    pet_t p;
    pet_init(&p, T0, 1);
    CHECK(strcmp(p.name, "Эдит") == 0);
    CHECK(strcmp(pet_title_kk(&p), "Қорап") == 0);
    static const char *const PERS[PET_SP_COUNT] = { "Мейірімді", "Жүйрік", "Сабырлы", "Батыл", "Қу" };
    static const char *const LEG[PET_SP_COUNT] = { "Мейір жұлдызы", "Найзағай", "Ақ қар", "Күн көзі", "Күміс ұшқын" };
    static const char *const STAGE[PET_STAGE_COUNT] = { "Қорап", "Бөпе-бот", "Кіші бот", "Жас бот", "Эдит" };
    for (int sp = 0; sp < PET_SP_COUNT; sp++) {
        CHECK(strcmp(pet_species_name_kk((pet_species_t)sp), PERS[sp]) == 0);
        CHECK(strcmp(pet_legend_name_kk((pet_species_t)sp), LEG[sp]) == 0);
        p.species = (uint8_t)sp;
        p.legend = false;
        for (int st = 0; st < PET_STAGE_COUNT; st++) {
            p.stage = (uint8_t)st;
            CHECK(strcmp(pet_title_kk(&p), STAGE[st]) == 0);
        }
    }
    /* saves from 1.0-1.2 carry an old default name (an animal, or Джой): it becomes Эдит; anything else stays */
    static const char *const OLD[] = { "Бота", "Құлыншақ", "Барысжан", "Қыран", "Түлкішек", "Джой" };
    for (int i = 0; i < 6; i++) {
        snprintf(p.name, PET_NAME_LEN, "%s", OLD[i]);
        CHECK(pet_rename_default(&p) && strcmp(p.name, "Эдит") == 0);
    }
    snprintf(p.name, PET_NAME_LEN, "Алмас");
    CHECK(!pet_rename_default(&p) && strcmp(p.name, "Алмас") == 0);
}

static void test_legends(void)
{
    pet_t p = hatched();
    p.species = PET_SP_FOAL;
    p.steps_total = 31000;
    CHECK(!pet_legend_ready(&p));                     /* only adults */
    p.born_at -= 8 * 86400;
    pet_tick(&p, T0 + 200, 12);
    CHECK(p.stage == PET_STAGE_ADULT && p.legend);
    CHECK(strcmp(pet_title_kk(&p), "Найзағай") == 0);

    pet_t e = hatched();
    e.species = PET_SP_EAGLE;
    e.born_at -= 8 * 86400;
    e.bond = 850;
    e.care_mistakes = 1;
    pet_tick(&e, T0 + 200, 12);
    CHECK(!e.legend && strcmp(pet_title_kk(&e), "Эдит") == 0);
    e.care_mistakes = 0;
    pet_tick(&e, T0 + 300, 12);
    CHECK(e.legend && strcmp(pet_title_kk(&e), "Күн көзі") == 0);
    for (int s = 0; s < PET_SP_COUNT; s++) CHECK(pet_legend_hint_kk((pet_species_t)s)[0] != 0);
}

static void test_migrate_v3(void)
{
    /* Build a 1.0.0 save byte by byte through the real v3 layout: start from a v4 pet and squeeze it. */
    unsigned char blob[256];
    size_t n = pet_save_v3_size();
    CHECK(n < sizeof(blob));
    memset(blob, 0, sizeof(blob));
    uint16_t v = 3;
    memcpy(blob, &v, 2);
    memcpy(blob + 2, "\xd0\x91\xd0\xbe\xd1\x82\xd0\xb0", 9);   /* "Бота" */
    pet_t p;
    /* stage/form/poop are at a fixed offset after the 5 timestamps and 6 stats */
    size_t off_stats = 24;                     /* 2 + 16 bytes name, padded to 8 for int64 */
    int64_t born = 1750000000;
    memcpy(blob + off_stats + 0, &born, 8);    /* born_at */
    int16_t stats[6] = {800, 700, 600, 500, 900, 950};
    memcpy(blob + off_stats + 40, stats, sizeof(stats));
    blob[off_stats + 52] = PET_STAGE_TEEN;
    CHECK(pet_migrate_v3(&p, blob, n));
    CHECK(p.version == PET_SAVE_VERSION && p.species == PET_SP_CAMEL && !p.legend);
    CHECK(strcmp(p.name, "Бота") == 0 && p.born_at == born && p.stage == PET_STAGE_TEEN);
    CHECK(p.fullness == 800 && p.bond == 950);
    CHECK(!pet_migrate_v3(&p, blob, n - 1));
    blob[0] = 2;
    CHECK(!pet_migrate_v3(&p, blob, n));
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
    test_egg_secret_decides_species();
    test_species_traits();
    test_robot_names();
    test_legends();
    test_migrate_v3();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
