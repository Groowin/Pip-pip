#!/usr/bin/env python3
"""Edith's free AI bridge. Runs on your PC / Raspberry Pi in the same Wi-Fi as the device.

    pip install -r requirements.txt
    cp .env.example .env   # fill in PET_KEY and one free LLM option
    python server.py

The device POSTs the owner's voice (PCM 16 kHz) to /talk and gets back Edith's face, subtitle,
an optional device action and the spoken reply as PCM. API keys never leave this computer."""
from __future__ import annotations

import base64
import hmac
import json
import time

import httpx
import uvicorn
from fastapi import FastAPI, HTTPException, Request
from fastapi.responses import JSONResponse, Response

from brain import MAX_HEARD_BYTES, PITCH_HZ, Brain, Memory, Reply, fit_bytes, species_of
from config import Config
from voice import RATE, make_stt, make_tts
from weather import Weather

MAX_UPLOAD = RATE * 2 * 15  # 15 s of audio
EVENTS = {"hatch", "evolve", "morning", "shake", "steps_goal", "legend"}

cfg = Config.from_env()
cfg.data_dir.mkdir(parents=True, exist_ok=True)
memory = Memory(cfg.data_dir / "memory.json")
brain = Brain(cfg.llm_base_url, cfg.llm_api_key, cfg.llm_model, memory)
weather = Weather(cfg.latitude, cfg.longitude, cfg.city)
stt = make_stt(cfg)
tts = make_tts(cfg)
app = FastAPI(title="Edith bridge", docs_url=None, redoc_url=None)


def check_key(request: Request) -> None:
    if not cfg.pet_key:
        return
    if not hmac.compare_digest(request.headers.get("x-pet-key", ""), cfg.pet_key):
        raise HTTPException(status_code=401, detail="bad pet key")


def read_state(request: Request) -> dict:
    raw = request.headers.get("x-pet-state", "")
    try:
        state = json.loads(base64.b64decode(raw).decode("utf-8", "replace")) if raw else {}
    except ValueError:
        state = {}
    return state if isinstance(state, dict) else {}


def pitch_shift_hz(state: dict) -> int:
    """Each steppe friend has its own voice: the eagle chick squeaks, the snow leopard purrs low."""
    return PITCH_HZ[species_of(state)]


def b64(text: str) -> str:
    return base64.b64encode(text.encode("utf-8")).decode("ascii")


def log_turn(kind: str, heard: str, rep: Reply, ms: int) -> None:
    rec = {"t": int(time.time()), "kind": kind, "heard": heard, "face": rep.face, "line": rep.line,
           "action": rep.action, "source": rep.source, "ms": ms}
    with open(cfg.data_dir / "turns.jsonl", "a", encoding="utf-8") as f:
        f.write(json.dumps(rec, ensure_ascii=False) + "\n")
    print(f"[{kind}] {heard!r} -> {rep.face} {rep.line!r} {rep.action!r} ({rep.source}, {ms} ms)")


async def answer(kind: str, heard: str, event: str | None, state: dict, t0: float) -> Response:
    rep = await brain.reply(heard if kind == "talk" else None, event, state, await weather.summary())
    pcm = await tts.speak(rep.line, pitch_shift_hz(state)) if rep.line else b""
    log_turn(kind if not event else f"event:{event}", heard, rep, int((time.monotonic() - t0) * 1000))
    headers = {
        "X-Face": rep.face,
        "X-Line-B64": b64(rep.line),
        "X-Heard-B64": b64(fit_bytes(heard[:150], MAX_HEARD_BYTES)),
        "X-Action": rep.action,
        "X-Sample-Rate": str(RATE),
    }
    return Response(content=pcm, media_type="application/octet-stream", headers=headers)


@app.get("/health")
async def health(request: Request):
    check_key(request)
    return JSONResponse({"ok": True, "llm": brain.configured, "stt": type(stt).__name__,
                         "tts": type(tts).__name__})


@app.post("/talk")
async def talk(request: Request):
    check_key(request)
    t0 = time.monotonic()
    pcm = await request.body()
    if len(pcm) > MAX_UPLOAD:
        raise HTTPException(status_code=413, detail="clip too long")
    state = read_state(request)
    heard = ""
    if cfg.test_mode and request.headers.get("x-test-text-b64"):
        heard = base64.b64decode(request.headers["x-test-text-b64"]).decode("utf-8", "replace")
    if not heard:
        try:
            heard = await stt.transcribe(pcm) if len(pcm) >= RATE // 2 else ""
        except (httpx.HTTPError, OSError, ValueError) as e:
            print(f"[stt] failed: {e!r}")  # answer with the offline "did not hear" line instead of HTTP 500
            heard = ""
    return await answer("talk", heard, None, state, t0)


@app.post("/event")
async def event(request: Request, name: str):
    check_key(request)
    if name not in EVENTS:
        raise HTTPException(status_code=400, detail="unknown event")
    return await answer("event", "", name, read_state(request), time.monotonic())


@app.get("/memory")
async def get_memory(request: Request):
    """What Edith remembers about you (for curiosity / cleanup)."""
    check_key(request)
    return JSONResponse({"facts": memory.facts, "history": memory.history})


@app.delete("/memory")
async def forget(request: Request):
    check_key(request)
    memory.facts, memory.history = [], []
    memory.save()
    return JSONResponse({"ok": True})


if __name__ == "__main__":
    if not cfg.pet_key:
        print("WARNING: PET_KEY is empty - anyone on your network can talk to the bridge.")
    if not brain.configured:
        print("NOTE: no LLM configured - Edith answers with simple offline rules (timers, alarm, time, weather).")
    uvicorn.run(app, host=cfg.host, port=cfg.port, log_level="warning")
