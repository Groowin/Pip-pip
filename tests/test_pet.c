// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "pet.h"

static int failures, checks;
#define CHECK(c) do { checks++; if (!(c)) { failures++; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int main(void)
{
    pet_t p;
    pet_init(&p);
    CHECK(pet_validate(&p) && !strcmp(p.name, "Эдит") && p.species == PET_SP_CAMEL);

    /* a save of version 2.3 with everything the pet had: the name and the character stay */
    uint8_t blob[sizeof(pet_t)];
    memset(blob, 0x5A, sizeof(blob));
    const uint16_t v = 4;
    memcpy(blob, &v, 2);
    memset(blob + 2, 0, PET_NAME_LEN);
    memcpy(blob + 2, "Айша", strlen("Айша"));
    blob[87] = PET_SP_FOX;
    memcpy(&p, blob, sizeof(p));
    CHECK(pet_validate(&p) && !strcmp(p.name, "Айша") && p.species == PET_SP_FOX);
    CHECK(!pet_rename_default(&p));
    p.species = PET_SP_COUNT;
    CHECK(!pet_validate(&p));
    p.species = 0;
    p.version = 3;
    CHECK(!pet_validate(&p));

    /* version 1.0.0: another layout, the name is at the same place */
    uint8_t old[256];
    memset(old, 0x11, sizeof(old));
    const size_t n = pet_save_v3_size();
    const uint16_t v3 = 3;
    memcpy(old, &v3, 2);
    memset(old + 2, 0, 16);
    memcpy(old + 2, "Бота", strlen("Бота"));
    CHECK(n <= sizeof(old) && pet_migrate_v3(&p, old, n) && pet_validate(&p) && !strcmp(p.name, "Бота"));
    CHECK(pet_rename_default(&p) && !strcmp(p.name, "Эдит"));
    CHECK(!pet_migrate_v3(&p, old, n - 1));
    old[0] = 2;
    CHECK(!pet_migrate_v3(&p, old, n));

    for (int i = 0; i < PET_FACE_COUNT; i++) {
        pet_face_t f;
        CHECK(pet_face_from_name(pet_face_name((pet_face_t)i), &f) && f == (pet_face_t)i);
    }
    pet_face_t f = PET_FACE_SAD;
    CHECK(!pet_face_from_name("nope", &f) && !pet_face_from_name(NULL, &f) && f == PET_FACE_SAD);
    CHECK(!strcmp(pet_species_id(PET_SP_EAGLE), "eagle") && !strcmp(pet_species_name_kk(PET_SP_FOAL), "Жүйрік"));

    printf("pet: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
