CORE   := ../firmware/main/core
CFLAGS := -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I$(CORE)

all: run

test_pet: test_pet.c $(CORE)/pet.c $(CORE)/pet.h
	$(CC) $(CFLAGS) -o $@ test_pet.c $(CORE)/pet.c

test_motion: test_motion.c $(CORE)/motion.c $(CORE)/motion.h
	$(CC) $(CFLAGS) -o $@ test_motion.c $(CORE)/motion.c -lm

run: test_pet test_motion test_sfx
	./test_pet
	./test_motion
	./test_sfx

clean:
	rm -f test_pet test_motion test_sfx

.PHONY: all run clean

test_sfx: test_sfx.c $(CORE)/sfx.c $(CORE)/sfx.h
	$(CC) $(CFLAGS) -o $@ test_sfx.c $(CORE)/sfx.c
