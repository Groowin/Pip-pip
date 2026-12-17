"""Unit tests for the bridge logic that does not need network or models: pytest bridge/tests"""
import asyncio
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from brain import (Brain, Memory, offline_reply, parse_reply, persona, species_of, valid_action,  # noqa: E402
                   words_to_numbers)
from voice import RATE, fade, float_to_pcm, pcm_to_float, resample, shifted_pitch  # noqa: E402
from weather import format_weather  # noqa: E402


def test_parse_plain_json():
    r = parse_reply('{"face":"love","line":"Сәлем!","action":"timer:300","remember":"Атым Алмас"}')
    assert (r.face, r.line, r.action, r.remember) == ("love", "Сәлем!", "timer:300", "Атым Алмас")


def test_parse_fenced_and_bad_values():
    r = parse_reply('Sure!\n```json\n{"face":"grumpy","line":"**Жарайды** 😀","action":"rm -rf"}\n```')
    assert r.face == "happy" and r.line == "Жарайды" and r.action == ""


def test_parse_non_json_falls_back_to_text():
    assert parse_reply("Сәлем, досым!").line == "Сәлем, досым!"
    assert parse_reply("") is None
    assert parse_reply('{"face":"happy","line":""}') is None


def test_long_line_is_cut_at_sentence():
    r = parse_reply('{"face":"idle","line":"' + "Бұл өте ұзақ сөйлем. " * 30 + '"}')
    assert len(r.line) <= 220 and r.line.endswith(".")


def test_actions():
    assert valid_action("timer:60") == "timer:60"
    assert valid_action("timer:0") == ""
    assert valid_action("timer:999999") == ""
    assert valid_action("alarm:7:30") == "alarm:7:30"
    assert valid_action("alarm:24:00") == ""
    assert valid_action("remind:water:90") == "remind:water:90"
    assert valid_action("remind:water:500") == ""
    assert valid_action("POMODORO") == "pomodoro"
    assert valid_action("reboot") == ""


def test_kazakh_numbers():
    assert words_to_numbers("он бес минутқа таймер") == "15 минутқа таймер"
    assert words_to_numbers("жиырма бес") == "25"
    assert words_to_numbers("жарты сағат") == "0.5 сағат"


def test_offline_rules():
    st = {"time": "10:30"}
    assert offline_reply("бес минутқа таймер қой", None, st, None).action == "timer:300"
    assert offline_reply("жарты сағат таймер қойшы", None, st, None).action == "timer:1800"
    assert offline_reply("мені 7:15 те оят", None, st, None).action == "alarm:7:15"
    assert "10:30" in offline_reply("сағат неше?", None, st, None).line
    assert offline_reply("ауа райы қандай", None, st, "Күн ашық.").line == "Күн ашық."
    assert offline_reply("", None, st, None).face == "surprised"
    assert offline_reply(None, "shake", st, None).face == "dizzy"


def test_memory_roundtrip(tmp_path):
    m = Memory(tmp_path / "mem.json")
    m.remember("Иесінің аты Алмас")
    m.remember("Иесінің аты Алмас")
    for i in range(20):
        m.add_turn(f"q{i}", f"a{i}")
    m2 = Memory(tmp_path / "mem.json")
    assert m2.facts == ["Иесінің аты Алмас"]
    assert len(m2.history) == 12 and m2.history[-1]["content"] == "a19"


def test_brain_without_llm_uses_rules(tmp_path):
    b = Brain("", "", "", Memory(tmp_path / "m.json"))
    r = asyncio.run(b.reply("он минутқа таймер қой", None, {}, None))
    assert r.action == "timer:600" and r.source == "offline"


def test_prompt_contains_state_and_facts(tmp_path):
    m = Memory(tmp_path / "m.json")
    m.remember("Футбол ұнайды")
    msgs = Brain("http://x", "", "m", m).build_messages("сәлем", None, {"fun": 40}, "Күн ашық.")
    assert '"fun": 40' in msgs[0]["content"] and "Футбол" in msgs[0]["content"]
    assert msgs[-1] == {"role": "user", "content": "сәлем"}


def test_pcm_helpers():
    t = np.linspace(0, 1, RATE, endpoint=False, dtype=np.float32)
    x = 0.5 * np.sin(2 * np.pi * 440 * t)
    back = pcm_to_float(float_to_pcm(x))
    assert np.max(np.abs(back - x)) < 1e-3
    assert len(resample(x, 22050)) == round(RATE * RATE / 22050)
    f = fade(x)
    assert f[0] == 0 and abs(f[-1]) < 1e-6


def test_weather_text():
    data = {"current": {"temperature_2m": -7.4, "apparent_temperature": -12, "weather_code": 71,
                        "wind_speed_10m": 9},
            "daily": {"temperature_2m_max": [-3], "temperature_2m_min": [-11],
                      "precipitation_probability_max": [60]}}
    s = format_weather("Алматы", data)
    assert "-7°C" in s and "аздап қар" in s and "60%" in s


def test_species_persona():
    assert species_of({}) == "camel" and species_of({"species": "dragon"}) == "camel"
    p = persona({"name": "Түлкішек", "species": "fox"})
    assert "Түлкішек" in p and "fox" in p and "legendary" not in p
    p = persona({"name": "Қыран", "species": "eagle", "legend": True})
    assert "Самұрық" in p


def test_species_events_offline():
    r = offline_reply(None, "hatch", {"name": "Құлыншақ", "species": "foal"}, None)
    assert "Құлыншақ" in r.line
    r = offline_reply(None, "legend", {"name": "Барысжан", "species": "snow_leopard", "legend": True}, None)
    assert "Ақ барыс" in r.line and r.face == "love"


def test_shifted_pitch():
    assert shifted_pitch("+25Hz", 15) == "+40Hz"
    assert shifted_pitch("+25Hz", -40) == "-15Hz"
    assert shifted_pitch("+25Hz", 0) == "+25Hz"
    assert shifted_pitch("+5%", 10) == "+5%"
    assert shifted_pitch("+95Hz", 15) == "+100Hz"


def test_prompt_uses_species(tmp_path):
    msgs = Brain("http://x", "", "m", Memory(tmp_path / "m.json")).build_messages(
        None, "legend", {"name": "Қыран", "species": "eagle", "legend": True}, None)
    sys_msg = msgs[0]["content"]
    assert sys_msg.startswith("You are Қыран, a golden eagle chick") and "Самұрық" in sys_msg
    assert "JSON" in sys_msg and msgs[-1]["content"].startswith("[event: legend]")
