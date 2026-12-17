"""HTTP-level tests of the bridge with speech models switched off: pytest bridge/tests"""
import base64
import os
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
os.environ.update({"STT_BACKEND": "none", "TTS_BACKEND": "none", "PET_KEY": "k", "LLM_BASE_URL": "",
                   "DATA_DIR": tempfile.mkdtemp(prefix="bridge-test-")})

import httpx  # noqa: E402
from fastapi.testclient import TestClient  # noqa: E402

import server  # noqa: E402
from brain import MAX_HEARD_BYTES, MAX_LINE_BYTES, clean_line, fit_bytes  # noqa: E402

import pytest  # noqa: E402

client = TestClient(server.app)


@pytest.fixture(autouse=True)
def no_weather_network(monkeypatch):
    async def none():
        return None

    monkeypatch.setattr(server.weather, "summary", none)


class FailingSTT:
    async def transcribe(self, pcm: bytes) -> str:
        raise httpx.HTTPStatusError("429", request=httpx.Request("POST", "http://x"), response=httpx.Response(429))


def test_stt_failure_gives_offline_reply_not_500(monkeypatch):
    monkeypatch.setattr(server, "stt", FailingSTT())
    r = client.post("/talk", content=b"\0" * 32000, headers={"x-pet-key": "k"})
    assert r.status_code == 200
    assert base64.b64decode(r.headers["x-line-b64"]).decode()


def test_line_fits_device_buffer_in_bytes():
    kk = "Қазақша ұзын сөйлем әрі өте көп әріп бар " * 20
    line = clean_line(kk)
    assert len(line.encode("utf-8")) <= MAX_LINE_BYTES


def test_fit_bytes_never_cuts_a_letter():
    assert fit_bytes("әәә", 5) == "әә"
    assert fit_bytes("abc", 10) == "abc"


def test_heard_header_fits_device_buffer(monkeypatch):
    class LongSTT:
        async def transcribe(self, pcm: bytes) -> str:
            return "сәлем 😀" * 100  # emoji are 4 bytes in UTF-8

    monkeypatch.setattr(server, "stt", LongSTT())
    r = client.post("/talk", content=b"\0" * 32000, headers={"x-pet-key": "k"})
    assert len(base64.b64decode(r.headers["x-heard-b64"])) <= MAX_HEARD_BYTES
