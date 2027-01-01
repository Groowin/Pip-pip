CORE   := ../firmware/main/core
CFLAGS := -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined -I$(CORE)

all: run

test_pet: test_pet.c $(CORE)/pet.c $(CORE)/pet.h
	$(CC) $(CFLAGS) -o $@ test_pet.c $(CORE)/pet.c

test_motion: test_motion.c $(CORE)/motion.c $(CORE)/motion.h
	$(CC) $(CFLAGS) -o $@ test_motion.c $(CORE)/motion.c -lm

run: test_pet test_motion test_sfx test_rules test_eyes test_gb test_wake test_devcmd test_stopwatch test_cal test_profile test_storeq test_now test_reps test_adpcm test_kws test_navmap
	./test_pet
	./test_motion
	./test_sfx
	./test_rules
	./test_eyes
	./test_gb
	./test_wake
	./test_devcmd
	./test_stopwatch
	./test_cal
	./test_profile
	./test_storeq
	./test_now
	./test_reps
	./test_adpcm
	./test_kws
	./test_navmap

clean:
	rm -f test_pet test_motion test_sfx test_rules test_eyes test_gb test_wake test_devcmd test_stopwatch test_cal test_profile test_storeq test_now test_reps test_adpcm test_kws test_navmap

.PHONY: all run clean

test_sfx: test_sfx.c $(CORE)/sfx.c $(CORE)/sfx.h
	$(CC) $(CFLAGS) -o $@ test_sfx.c $(CORE)/sfx.c

test_rules: test_rules.c $(CORE)/rules.c $(CORE)/rules.h
	$(CC) $(CFLAGS) -o $@ test_rules.c $(CORE)/rules.c

test_eyes: test_eyes.c $(CORE)/eyes.c $(CORE)/eyes.h $(CORE)/pet.h
	$(CC) $(CFLAGS) -o $@ test_eyes.c $(CORE)/eyes.c -lm

test_navmap: test_navmap.c $(CORE)/navmap.c $(CORE)/navmap.h
	$(CC) $(CFLAGS) -o $@ test_navmap.c $(CORE)/navmap.c -lm

test_gb: test_gb.c $(CORE)/gb_proto.c $(CORE)/gb_proto.h $(CORE)/navmap.c $(CORE)/navmap.h $(CORE)/rules.c $(CORE)/notif.c $(CORE)/notif.h
	$(CC) $(CFLAGS) -o $@ test_gb.c $(CORE)/gb_proto.c $(CORE)/navmap.c $(CORE)/rules.c $(CORE)/notif.c -lm

# not part of run: needs the lines the app's own tests write
app_lines: app_lines.c $(CORE)/gb_proto.c $(CORE)/gb_proto.h $(CORE)/rules.c $(CORE)/notif.c $(CORE)/notif.h
	$(CC) $(CFLAGS) -o $@ app_lines.c $(CORE)/gb_proto.c $(CORE)/navmap.c $(CORE)/rules.c $(CORE)/notif.c -lm

test_wake: test_wake.c $(CORE)/wake_gate.c $(CORE)/wake_gate.h
	$(CC) $(CFLAGS) -o $@ test_wake.c $(CORE)/wake_gate.c

test_devcmd: test_devcmd.c $(CORE)/devcmd.c $(CORE)/devcmd.h
	$(CC) $(CFLAGS) -o $@ test_devcmd.c $(CORE)/devcmd.c

test_stopwatch: test_stopwatch.c $(CORE)/stopwatch.c $(CORE)/stopwatch.h
	$(CC) $(CFLAGS) -o $@ test_stopwatch.c $(CORE)/stopwatch.c

test_cal: test_cal.c $(CORE)/calendar.c $(CORE)/calendar.h
	$(CC) $(CFLAGS) -o $@ test_cal.c $(CORE)/calendar.c

test_profile: test_profile.c $(CORE)/profile.c $(CORE)/profile.h
	$(CC) $(CFLAGS) -o $@ test_profile.c $(CORE)/profile.c

test_now: test_now.c $(CORE)/now.c $(CORE)/now.h
	$(CC) $(CFLAGS) -o $@ test_now.c $(CORE)/now.c

test_storeq: test_storeq.c $(CORE)/storeq.c $(CORE)/storeq.h
	$(CC) $(CFLAGS) -o $@ test_storeq.c $(CORE)/storeq.c

test_reps: test_reps.c $(CORE)/reps.c $(CORE)/reps.h
	$(CC) $(CFLAGS) -o $@ test_reps.c $(CORE)/reps.c -lm

test_adpcm: test_adpcm.c $(CORE)/adpcm.c $(CORE)/adpcm.h
	$(CC) $(CFLAGS) -o $@ test_adpcm.c $(CORE)/adpcm.c -lm

test_kws: test_kws.c $(CORE)/kws.c $(CORE)/kws.h $(CORE)/kws_model.h
	$(CC) $(CFLAGS) -O2 -D_GNU_SOURCE -o $@ test_kws.c $(CORE)/kws.c -lm
