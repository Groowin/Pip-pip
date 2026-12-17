"""Speech to text and text to speech, all free:
  STT  local faster-whisper (offline) or Groq's free Whisper API
  TTS  edge-tts (free Microsoft neural voices incl. Kazakh) or Piper (offline, kk_KZ voices)
Audio on the wire is PCM s16le mono 16 kHz, the device's native format."""
from __future__ import annotations

import asyncio
import io
import re
import wave

import httpx
import numpy as np

RATE = 16000


# ---------------------------------------------------------------------------------------------------
# PCM helpers

def pcm_to_float(pcm: bytes) -> np.ndarray:
    return np.frombuffer(pcm[: len(pcm) // 2 * 2], dtype="<i2").astype(np.float32) / 32768.0


def float_to_pcm(x: np.ndarray) -> bytes:
    return (np.clip(x, -1.0, 1.0) * 32767.0).astype("<i2").tobytes()


def resample(x: np.ndarray, src: int, dst: int = RATE) -> np.ndarray:
    if src == dst or len(x) == 0:
        return x
    n = int(round(len(x) * dst / src))
    return np.interp(np.linspace(0, len(x) - 1, n), np.arange(len(x)), x).astype(np.float32)


def wav_bytes(pcm: bytes, rate: int = RATE) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(pcm)
    return buf.getvalue()


def normalize(x: np.ndarray, peak: float = 0.9) -> np.ndarray:
    """Quiet microphones: scale so speech uses the range (no-op on silence)."""
    m = float(np.max(np.abs(x))) if len(x) else 0.0
    return x * (peak / m) if 0.01 < m < peak else x


def fade(x: np.ndarray, ms: int = 8) -> np.ndarray:
    n = min(len(x) // 2, RATE * ms // 1000)
    if n:
        ramp = np.linspace(0, 1, n, dtype=np.float32)
        x = x.copy()
        x[:n] *= ramp
        x[-n:] *= ramp[::-1]
    return x


# ---------------------------------------------------------------------------------------------------
# speech to text

class LocalWhisper:
    def __init__(self, model: str, language: str):
        from faster_whisper import WhisperModel  # heavy import: only when used

        self.language = None if language == "auto" else language
        self.model = WhisperModel(model, device="auto", compute_type="int8")

    def _run(self, pcm: bytes) -> str:
        audio = normalize(pcm_to_float(pcm))
        segments, _ = self.model.transcribe(audio, language=self.language, beam_size=5, vad_filter=True,
                                            initial_prompt="Hi Joy! Джой, таймер қой. Ауа райы қандай?")
        return " ".join(s.text.strip() for s in segments).strip()

    async def transcribe(self, pcm: bytes) -> str:
        return await asyncio.to_thread(self._run, pcm)


class GroqWhisper:
    URL = "https://api.groq.com/openai/v1/audio/transcriptions"

    def __init__(self, api_key: str, language: str, model: str = "whisper-large-v3"):
        self.api_key, self.model = api_key, model
        self.language = None if language == "auto" else language

    async def transcribe(self, pcm: bytes) -> str:
        data = {"model": self.model, "response_format": "json", "temperature": "0"}
        if self.language:
            data["language"] = self.language
        files = {"file": ("speech.wav", wav_bytes(float_to_pcm(normalize(pcm_to_float(pcm)))), "audio/wav")}
        async with httpx.AsyncClient(timeout=30) as c:
            r = await c.post(self.URL, data=data, files=files, headers={"Authorization": f"Bearer {self.api_key}"})
            r.raise_for_status()
            return str(r.json().get("text", "")).strip()


class NoSTT:
    async def transcribe(self, pcm: bytes) -> str:
        return ""


# ---------------------------------------------------------------------------------------------------
# text to speech

def shifted_pitch(base: str, shift_hz: int) -> str:
    """'+25Hz' shifted by 15 -> '+40Hz'. Anything that is not a plain Hz value is left as configured."""
    m = re.fullmatch(r"([+-]?\d+)Hz", base.strip())
    if not m or not shift_hz:
        return base
    hz = max(-100, min(100, int(m[1]) + shift_hz))
    return f"{hz:+d}Hz"


class EdgeTTS:
    def __init__(self, voice: str, pitch: str, rate: str):
        self.voice, self.pitch, self.rate = voice, pitch, rate

    async def speak(self, text: str, shift_hz: int = 0) -> bytes:
        import edge_tts
        import miniaudio

        mp3 = bytearray()
        com = edge_tts.Communicate(text, self.voice, pitch=shifted_pitch(self.pitch, shift_hz), rate=self.rate)
        async for chunk in com.stream():
            if chunk["type"] == "audio":
                mp3 += chunk["data"]
        if not mp3:
            return b""
        dec = miniaudio.decode(bytes(mp3), output_format=miniaudio.SampleFormat.SIGNED16,
                               nchannels=1, sample_rate=RATE)
        return float_to_pcm(fade(pcm_to_float(dec.samples.tobytes())))


class PiperTTS:
    def __init__(self, model_path: str):
        from piper import PiperVoice

        self.voice = PiperVoice.load(model_path)

    def _run(self, text: str) -> bytes:
        buf = io.BytesIO()
        with wave.open(buf, "wb") as w:
            if hasattr(self.voice, "synthesize_wav"):  # piper-tts >= 1.3
                self.voice.synthesize_wav(text, w)
            else:
                self.voice.synthesize(text, w)
        buf.seek(0)
        with wave.open(buf, "rb") as r:
            rate = r.getframerate()
            x = pcm_to_float(r.readframes(r.getnframes()))
        return float_to_pcm(fade(resample(x, rate)))

    async def speak(self, text: str, shift_hz: int = 0) -> bytes:
        return await asyncio.to_thread(self._run, text)


class NoTTS:
    async def speak(self, text: str, shift_hz: int = 0) -> bytes:
        return b""


class FallbackTTS:
    """Try the primary voice, fall back to the offline one (e.g. edge-tts when the internet is down)."""

    def __init__(self, primary, backup):
        self.primary, self.backup = primary, backup

    async def speak(self, text: str, shift_hz: int = 0) -> bytes:
        try:
            pcm = await self.primary.speak(text, shift_hz)
            if pcm:
                return pcm
        except Exception as e:  # noqa: BLE001 - any network/codec failure -> backup voice
            print(f"[tts] primary failed: {e!r}")
        return await self.backup.speak(text, shift_hz) if self.backup else b""


def make_stt(cfg):
    if cfg.stt_backend == "groq" and cfg.groq_api_key:
        return GroqWhisper(cfg.groq_api_key, cfg.stt_language)
    if cfg.stt_backend == "none":
        return NoSTT()
    return LocalWhisper(cfg.whisper_model, cfg.stt_language)


def make_tts(cfg):
    piper = PiperTTS(cfg.piper_model) if cfg.piper_model else None
    if cfg.tts_backend == "edge":
        return FallbackTTS(EdgeTTS(cfg.edge_voice, cfg.edge_pitch, cfg.edge_rate), piper)
    if cfg.tts_backend == "piper" and piper:
        return piper
    return NoTTS()
