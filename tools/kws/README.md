# How «Эдит» was trained

A streaming network of about 33 000 numbers that hears one word. It runs on the chip all the time
(`firmware/main/core/kws.c`), needs no network, and was trained only on synthetic voices and open recordings.

Nothing here is needed to build the firmware. The steps, in one working folder:

1. `tts/`: [Piper voices of sherpa-onnx](https://github.com/k2-fsa/sherpa-onnx/releases/tag/tts-models):
   `kk_KZ` iseke, issai, raya; `ru_RU` denis, dmitri, irina, ruslan; `en_US` libritts_r (904 speakers), arctic,
   l2arctic; `en_GB` vctk; and the Turkish, Polish, Czech, Slovak, Ukrainian, Serbian, Romanian, Hungarian, Finnish and
   Georgian ones. Many voices matter more than a larger network or a longer training: with twelve voices it knew
   those and missed most others.
2. `clips.py PART PARTS SECONDS` and `clips_more.py PART SECONDS`: say the name and words that sound like it
   (`words.py`), write `syn*.pkl`.
3. `kk_kz_{train,dev,test}.npy`, `ru_ru_{train,dev,test}.npy`: the recordings of FLEURS (CC BY 4.0), 16 kHz, 16 bit,
   one after another in one array.
4. `bank.py PART SECONDS [all]`: the clips in rooms, noise and other loudness, as sound pictures. Without `all` it
   leaves out the voices of step 6; the published network heard them in a last round.
5. `train.py SECONDS model.pt [start.pt]`: trains; the parts of real speech that sound most like the name are looked
   for again and again.
6. `ev.py model.pt`: voices the training never heard (raya, one of issai, irina, libritts from 800), and false alarms
   per hour of recordings it never heard. Before the last round: 92 % of the names at 4.6 false alarms an hour of
   speech without a pause, 80 % at 0.5, 56 % at none in 7.9 hours.
7. `export.py model.pt STRICT NORMAL EASY`: writes `firmware/main/core/kws_model.h` with the three limits, and
   `parity.pcm`, `parity.f32` for `tests/test_kws parity.pcm parity.f32`. `testdata.py model.pt NORMAL` picks the clips of `tests/data`.
