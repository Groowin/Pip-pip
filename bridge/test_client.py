#!/usr/bin/env python3
"""Talk to the bridge like the device does, without the device.

    python test_client.py --wav question.wav          # any mono/stereo 16-bit WAV
    python test_client.py --text "5 минутқа таймер қой"  # needs BRIDGE_TEST=1 on the server
    python test_client.py --event hatch

Saves Edith's voice to reply.wav and prints the face, subtitle and action."""
from __future__ import annotations

import argparse
import base64
import json
import wave

import httpx
import numpy as np

from config import Config
from voice import RATE, float_to_pcm, pcm_to_float, resample, wav_bytes

STATE = {"name": "Эдит", "stage": "Кіші бот", "fullness": 70, "fun": 60, "energy": 80, "hygiene": 90,
         "health": 100, "bond": 50, "asleep": False, "time": "10:30", "timer_left": -1, "lang": "kk"}


def load_wav(path: str) -> bytes:
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            raise SystemExit("need a 16-bit WAV")
        x = pcm_to_float(w.readframes(w.getnframes()))
        if w.getnchannels() == 2:
            x = x.reshape(-1, 2).mean(axis=1)
        return float_to_pcm(resample(x.astype(np.float32), w.getframerate()))


def main() -> None:
    cfg = Config.from_env()
    ap = argparse.ArgumentParser()
    ap.add_argument("--url", default=f"http://127.0.0.1:{cfg.port}")
    ap.add_argument("--wav")
    ap.add_argument("--text")
    ap.add_argument("--event")
    ap.add_argument("--out", default="reply.wav")
    a = ap.parse_args()

    headers = {"X-Pet-Key": cfg.pet_key,
               "X-Pet-State": base64.b64encode(json.dumps(STATE, ensure_ascii=False).encode()).decode()}
    if a.event:
        r = httpx.post(f"{a.url}/event", params={"name": a.event}, headers=headers, timeout=60)
    else:
        body = load_wav(a.wav) if a.wav else b"\0\0" * RATE
        if a.text:
            headers["X-Test-Text-B64"] = base64.b64encode(a.text.encode()).decode()
        r = httpx.post(f"{a.url}/talk", content=body, headers=headers, timeout=60)
    r.raise_for_status()
    dec = lambda k: base64.b64decode(r.headers.get(k, "")).decode("utf-8")  # noqa: E731
    print("heard :", dec("x-heard-b64"))
    print("face  :", r.headers.get("x-face"))
    print("line  :", dec("x-line-b64"))
    print("action:", r.headers.get("x-action") or "-")
    if r.content:
        with open(a.out, "wb") as f:
            f.write(wav_bytes(r.content))
        print(f"voice : {len(r.content) / 2 / RATE:.1f} s -> {a.out}")
    else:
        print("voice : (none)")


if __name__ == "__main__":
    main()
