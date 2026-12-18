CORE   := ../firmware/main/core
CFLAGS := -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I$(CORE)

all: run

test_pet: test_pet.c $(CORE)/pet.c $(CORE)/pet.h
	$(CC) $(CFLAGS) -o $@ test_pet.c $(CORE)/pet.c

test_motion: test_motion.c $(CORE)/motion.c $(CORE)/motion.h
	$(CC) $(CFLAGS) -o $@ test_motion.c $(CORE)/motion.c -lm

run: test_pet test_motion test_sfx test_rules test_eyes test_gb test_wake test_voice
	./test_pet
	./test_motion
	./test_sfx
	./test_rules
	./test_eyes
	./test_gb
	./test_wake
	./test_voice

clean:
	rm -f test_pet test_motion test_sfx test_rules test_eyes test_gb test_wake test_voice

.PHONY: all run clean

test_sfx: test_sfx.c $(CORE)/sfx.c $(CORE)/sfx.h
	$(CC) $(CFLAGS) -o $@ test_sfx.c $(CORE)/sfx.c

test_rules: test_rules.c $(CORE)/rules.c $(CORE)/rules.h
	$(CC) $(CFLAGS) -o $@ test_rules.c $(CORE)/rules.c

test_eyes: test_eyes.c $(CORE)/eyes.c $(CORE)/eyes.h $(CORE)/pet.h
	$(CC) $(CFLAGS) -o $@ test_eyes.c $(CORE)/eyes.c -lm

test_gb: test_gb.c $(CORE)/gb_proto.c $(CORE)/gb_proto.h $(CORE)/rules.c $(CORE)/notif.c $(CORE)/notif.h
	$(CC) $(CFLAGS) -o $@ test_gb.c $(CORE)/gb_proto.c $(CORE)/rules.c $(CORE)/notif.c -lm

test_wake: test_wake.c $(CORE)/wake_gate.c $(CORE)/wake_gate.h
	$(CC) $(CFLAGS) -o $@ test_wake.c $(CORE)/wake_gate.c

test_voice: test_voice.c $(CORE)/voice_cmd.c $(CORE)/voice_cmd.h
	$(CC) $(CFLAGS) -o $@ test_voice.c $(CORE)/voice_cmd.c
