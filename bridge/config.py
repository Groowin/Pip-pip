"""Bridge settings, read from environment variables or bridge/.env (see .env.example)."""
from __future__ import annotations

import os
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent


def load_dotenv(path: Path = HERE / ".env") -> None:
    """Minimal .env reader (KEY=VALUE lines, # comments); real environment variables win."""
    if not path.exists():
        return
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        value = value.strip().strip('"').strip("'")
        os.environ.setdefault(key.strip(), value)


def _env(name: str, default: str = "") -> str:
    return os.environ.get(name, default).strip()


@dataclass
class Config:
    host: str = "0.0.0.0"
    port: int = 8765
    pet_key: str = ""

    # speech to text: "local" (faster-whisper on this PC) or "groq" (free Whisper API)
    stt_backend: str = "local"
    whisper_model: str = "small"
    stt_language: str = "kk"          # "auto" lets Whisper detect (mixed Kazakh/Russian)
    groq_api_key: str = ""

    # language model: any OpenAI-compatible endpoint (Gemini, Groq, Ollama, LM Studio ...)
    llm_base_url: str = ""
    llm_api_key: str = ""
    llm_model: str = ""

    # text to speech: "edge" (free Microsoft voices, online), "piper" (offline), "none"
    tts_backend: str = "edge"
    edge_voice: str = "kk-KZ-AigulNeural"
    edge_pitch: str = "+25Hz"          # a little higher: a baby voice; each species shifts it
    edge_rate: str = "+5%"
    piper_model: str = ""

    # weather (Open-Meteo, no key needed)
    latitude: float = 43.238
    longitude: float = 76.889
    city: str = "Алматы"

    data_dir: Path = field(default_factory=lambda: HERE / "data")
    test_mode: bool = False

    @classmethod
    def from_env(cls) -> "Config":
        load_dotenv()
        c = cls()
        c.host = _env("BRIDGE_HOST", c.host)
        c.port = int(_env("BRIDGE_PORT", str(c.port)))
        c.pet_key = _env("PET_KEY")
        c.stt_backend = _env("STT_BACKEND", c.stt_backend).lower()
        c.whisper_model = _env("WHISPER_MODEL", c.whisper_model)
        c.stt_language = _env("STT_LANGUAGE", c.stt_language).lower()
        c.groq_api_key = _env("GROQ_API_KEY")
        c.llm_base_url = _env("LLM_BASE_URL").rstrip("/")
        c.llm_api_key = _env("LLM_API_KEY")
        c.llm_model = _env("LLM_MODEL")
        c.tts_backend = _env("TTS_BACKEND", c.tts_backend).lower()
        c.edge_voice = _env("EDGE_VOICE", c.edge_voice)
        c.edge_pitch = _env("EDGE_PITCH", c.edge_pitch)
        c.edge_rate = _env("EDGE_RATE", c.edge_rate)
        c.piper_model = _env("PIPER_MODEL")
        c.latitude = float(_env("LATITUDE", str(c.latitude)))
        c.longitude = float(_env("LONGITUDE", str(c.longitude)))
        c.city = _env("CITY", c.city)
        if _env("DATA_DIR"):
            c.data_dir = Path(_env("DATA_DIR"))
        c.test_mode = _env("BRIDGE_TEST") == "1"
        return c
