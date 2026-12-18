"""Edith's mind: builds the prompt, calls any OpenAI-compatible LLM, validates the JSON answer,
remembers small facts about the owner, and falls back to simple Kazakh rules when no LLM answers."""
from __future__ import annotations

import json
import re
import time
from dataclasses import dataclass
from pathlib import Path

import httpx

FACES = ("idle", "happy", "love", "surprised", "dizzy", "sad", "angry",
         "sleepy", "sleeping", "hungry", "sick", "eating")

MAX_LINE = 220
MAX_LINE_BYTES = 400   # device subtitle buffer (firmware net.c reply_t.line) minus NUL
MAX_HEARD_BYTES = 300  # device reply_t.heard minus NUL
MAX_FACTS = 24
HISTORY_TURNS = 6

# Edith is a small robot with one of five personalities; the box's secret decides which. The ids stay the
# old species names ("camel", ...) because the device protocol sends them.
ROBOT_NAME = "Эдит"
SPECIES = {
    "camel": ("Мейірімді", "kind and caring; you notice when your owner is tired and love warm words"),
    "foal": ("Жүйрік", "fast, bouncy and sporty; you cheer every step and love races"),
    "snow_leopard": ("Сабырлы", "calm and thoughtful; you love quiet focus and gentle jokes"),
    "eagle": ("Батыл", "brave, curious and sharp-eyed; you notice details and love to win games"),
    "fox": ("Қу", "sly, witty and playful; you love riddles, coins and harmless tricks"),
}
LEGENDS = {
    "camel": "Мейір жұлдызы (Star of Kindness), a glowing legendary robot",
    "foal": "Найзағай (Lightning), the fastest legendary robot",
    "snow_leopard": "Ақ қар (White Snow), a calm silver legendary robot",
    "eagle": "Күн көзі (Eye of the Sun), a golden legendary robot",
    "fox": "Күміс ұшқын (Silver Spark), a sparkling legendary robot",
}
LEGEND_KK = {"camel": "Мейір жұлдызы", "foal": "Найзағай", "snow_leopard": "Ақ қар", "eagle": "Күн көзі",
             "fox": "Күміс ұшқын"}
# Voice pitch per personality, relative to EDGE_PITCH: Жүйрік squeaks, Сабырлы speaks low.
PITCH_HZ = {"camel": 0, "foal": 5, "snow_leopard": -15, "eagle": 15, "fox": 8}


def species_of(state: dict) -> str:
    sp = state.get("species")
    return sp if sp in SPECIES else "camel"


def persona(state: dict) -> str:
    sp = species_of(state)
    personality, character = SPECIES[sp]
    name = str(state.get("name") or ROBOT_NAME)[:24]
    who = f"You are {name}, a friendly robot helper with big glowing eyes (personality: {personality})"
    if state.get("legend"):
        who += f" who has grown into {LEGENDS[sp]} (you are proud of it, but still kind)"
    return (who + ", living inside a small round screen that your owner carries.\n"
            f"Your character: {character}.\n"
            "You are their smart, cheerful friend AND a practical helper: talk like a caring peer, "
            "never like a baby.")


SYSTEM_RULES = """

Rules:
- Always answer in Kazakh (Cyrillic), unless the owner clearly speaks another language: then use theirs.
- Stay in character. Short: 1-2 sentences, at most 200 characters.
  Your words are spoken aloud, so no emoji, no lists, no markdown.
- Be genuinely useful: answer questions, explain simply, encourage, suggest a break or water when it fits.
- Never invent facts about the owner. If you do not know something, say so kindly.
- You can change things on the device with ONE action:
    "timer:<seconds>"        start a countdown (e.g. 5 minutes -> "timer:300")
    "alarm:<HH>:<MM>"        set the wake-up alarm (24 h)
    "remind:water:<min>"     water reminder every N minutes (0 = off)
    "remind:stand:<min>"     stand-up reminder every N minutes (0 = off)
    "pomodoro"               start a 25-minute focus session
    "feed" | "clean" | "sleep" | "medicine"   take care of yourself when asked
    ""                       no action
- Choose your face from: idle, happy, love, surprised, dizzy, sad, angry, sleepy, sleeping, hungry, sick, eating.
- If the owner tells you something worth remembering about them (name, birthday, likes, goals),
  put a short note in "remember" (Kazakh, max 100 characters), else "".

Reply with ONLY a JSON object: {"face": "...", "line": "...", "action": "...", "remember": "..."}"""

EVENT_HINTS = {
    "hatch": "You have just switched on for the first time, climbed out of your box and see your owner. Greet them.",
    "evolve": "You have just grown into a new stage (see state.stage). Celebrate it.",
    "morning": "It is morning and your owner just picked you up. Say good morning, mention the weather if known.",
    "shake": "Your owner shook you hard. You are dizzy; complain playfully.",
    "steps_goal": "Your owner reached today's step goal. Praise them.",
    "legend": "Thanks to your owner's care you have just become legendary (see state.legend). "
              "Tell them, with wonder, what you became.",
}


@dataclass
class Reply:
    face: str = "happy"
    line: str = ""
    action: str = ""
    remember: str = ""
    source: str = "llm"


# ---------------------------------------------------------------------------------------------------
# validation

_ACTION_RES = [
    (re.compile(r"^timer:(\d{1,6})$"), lambda m: 1 <= int(m[1]) <= 12 * 3600),
    (re.compile(r"^alarm:(\d{1,2}):(\d{2})$"), lambda m: int(m[1]) < 24 and int(m[2]) < 60),
    (re.compile(r"^remind:(water|stand):(\d{1,3})$"), lambda m: int(m[2]) <= 240),
    (re.compile(r"^(pomodoro|feed|clean|sleep|medicine)$"), lambda m: True),
]


def valid_action(action: str) -> str:
    action = (action or "").strip().lower()
    for rx, ok in _ACTION_RES:
        m = rx.match(action)
        if m and ok(m):
            return action
    return ""


def fit_bytes(text: str, max_bytes: int) -> str:
    """Longest prefix of text whose UTF-8 form fits max_bytes (never cuts a letter in half)."""
    raw = text.encode("utf-8")
    if len(raw) <= max_bytes:
        return text
    return raw[:max_bytes].decode("utf-8", "ignore")


def clean_line(text: str) -> str:
    text = re.sub(r"[*_#`>\[\]]", "", text or "")          # markdown
    text = re.sub(r"[\U0001F000-\U0001FAFF\u2600-\u27BF]", "", text)  # emoji (not in the device font)
    text = re.sub(r"\s+", " ", text).strip()
    if len(text) > MAX_LINE:
        cut = text[:MAX_LINE]
        end = max(cut.rfind("."), cut.rfind("!"), cut.rfind("?"))
        text = cut[: end + 1] if end > 60 else cut.rstrip() + "…"
    if len(text.encode("utf-8")) > MAX_LINE_BYTES:  # Kazakh letters are 2 bytes, emoji-free text still
        text = fit_bytes(text, MAX_LINE_BYTES - 3).rstrip() + "…"
    return text


def parse_reply(raw: str) -> Reply | None:
    """Extracts the JSON object from an LLM answer (tolerates code fences and chatter)."""
    if not raw:
        return None
    m = re.search(r"\{.*\}", raw, re.S)
    obj = None
    if m:
        try:
            obj = json.loads(m.group(0))
        except json.JSONDecodeError:
            obj = None
    if not isinstance(obj, dict):
        line = clean_line(raw)
        return Reply(line=line) if line else None
    face = str(obj.get("face", "happy")).strip().lower()
    line = clean_line(str(obj.get("line", "")))
    if not line:
        return None
    return Reply(
        face=face if face in FACES else "happy",
        line=line,
        action=valid_action(str(obj.get("action", ""))),
        remember=clean_line(str(obj.get("remember", "")))[:100],
    )


# ---------------------------------------------------------------------------------------------------
# offline rules (no LLM configured, or it failed)

_NUM_WORDS = {
    "нөл": 0, "бір": 1, "екі": 2, "үш": 3, "төрт": 4, "бес": 5, "алты": 6, "жеті": 7, "сегіз": 8,
    "тоғыз": 9, "он": 10, "жиырма": 20, "отыз": 30, "қырық": 40, "елу": 50, "алпыс": 60,
    "жарты": 0.5,
}


def words_to_numbers(text: str) -> str:
    """'он бес минут' -> '15 минут' (simple Kazakh numerals up to 69)."""
    out, acc = [], None
    for tok in text.split():
        v = _NUM_WORDS.get(tok.strip(",.!?"))
        if v is not None:
            acc = (acc or 0) + v
            continue
        if acc is not None:
            out.append(str(acc).rstrip("0").rstrip(".") if isinstance(acc, float) else str(acc))
            acc = None
        out.append(tok)
    if acc is not None:
        out.append(str(acc))
    return " ".join(out)


def offline_reply(heard: str | None, event: str | None, state: dict, weather: str | None) -> Reply:
    if event:
        name = str(state.get("name") or ROBOT_NAME)[:24]
        lines = {
            "hatch": ("love", f"Сәлем! Мен — {name}, сенің көмекші досыңмын!"),
            "evolve": ("happy", "Қара, мен өсіп кеттім! Рахмет қамқорлығың үшін!"),
            "morning": ("happy", "Қайырлы таң! " + (weather or "Бүгін керемет күн болады!")),
            "shake": ("dizzy", "Ойбай, басым айналып кетті! Ақырын!"),
            "steps_goal": ("love", "Жарайсың! Бүгінгі қадам мақсатың орындалды!"),
            "legend": ("love", f"Ғажап! Мен енді — {LEGEND_KK[species_of(state)]}! Бәрі сенің арқаңда!"),
        }
        face, line = lines.get(event, ("happy", "Мен осындамын!"))
        return Reply(face=face, line=clean_line(line), source="offline")

    text = words_to_numbers((heard or "").lower())
    if not text.strip():
        return Reply(face="surprised", line="Ештеңе естімедім. Тағы айтшы?", source="offline")

    m = re.search(r"(\d+(?:[.,]\d+)?)\s*(секунд|сек|минут|мин|сағат)", text)
    if m and re.search(r"таймер|қой|қос|есепте|еске сал|ояту", text):
        n = float(m[1].replace(",", "."))
        unit = m[2]
        secs = int(n * (1 if unit.startswith("сек") else 3600 if unit == "сағат" else 60))
        if 1 <= secs <= 12 * 3600:
            return Reply(face="happy", line=f"Жарайды, таймер қойдым: {m[1]} {unit}.",
                         action=f"timer:{secs}", source="offline")

    m = re.search(r"(\d{1,2})[:.\s](\d{2})", text)
    if m and re.search(r"оят|будильник|дабыл", text):
        h, mi = int(m[1]), int(m[2])
        if h < 24 and mi < 60:
            return Reply(face="happy", line=f"Ертең {h:02d}:{mi:02d}-де оятамын!",
                         action=f"alarm:{h}:{mi:02d}", source="offline")

    if re.search(r"помодоро|назар|жұмыс істей", text):
        return Reply(face="happy", line="Кеттік! Жиырма бес минут тек жұмыс.", action="pomodoro", source="offline")
    if re.search(r"сағат неше|уақыт қанша|қазір неше", text):
        return Reply(face="idle", line=f"Қазір сағат {state.get('time', '?')}.", source="offline")
    if re.search(r"ауа райы|аяз|суық па|ыстық па|жаңбыр", text):
        return Reply(face="idle", line=weather or "Ауа райын қазір біле алмадым.", source="offline")
    if re.search(r"сәлем|салем|қалайсың", text):
        return Reply(face="happy", line="Сәлем! Мен жақсымын, сені көргеніме қуаныштымын!", source="offline")
    if re.search(r"жақсы көремін|сүйемін", text):
        return Reply(face="love", line="Мен де сені жақсы көремін!", source="offline")
    return Reply(face="sad", line="Кешір, қазір миым желіге қосылмай тұр. Таймер не ояту қоя аламын!",
                 source="offline")


# ---------------------------------------------------------------------------------------------------

class Memory:
    """Small JSON file: facts about the owner + the last few exchanges."""

    def __init__(self, path: Path):
        self.path = path
        self.facts: list[str] = []
        self.history: list[dict] = []
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
            self.facts = [str(f) for f in data.get("facts", [])][-MAX_FACTS:]
            self.history = list(data.get("history", []))[-2 * HISTORY_TURNS:]
        except (OSError, ValueError):
            pass

    def add_turn(self, user: str, assistant: str) -> None:
        self.history += [{"role": "user", "content": user}, {"role": "assistant", "content": assistant}]
        self.history = self.history[-2 * HISTORY_TURNS:]
        self.save()

    def remember(self, fact: str) -> None:
        fact = fact.strip()
        if fact and fact not in self.facts:
            self.facts = (self.facts + [fact])[-MAX_FACTS:]
            self.save()

    def save(self) -> None:
        self.path.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps({"facts": self.facts, "history": self.history}, ensure_ascii=False, indent=1),
                       encoding="utf-8")
        tmp.replace(self.path)


class Brain:
    def __init__(self, base_url: str, api_key: str, model: str, memory: Memory):
        self.base_url, self.api_key, self.model = base_url, api_key, model
        self.memory = memory
        self._json_mode = True
        self._client = httpx.AsyncClient(timeout=25)

    @property
    def configured(self) -> bool:
        return bool(self.base_url and self.model)

    def build_messages(self, heard: str | None, event: str | None, state: dict, weather: str | None) -> list[dict]:
        ctx = [f"Device state: {json.dumps(state, ensure_ascii=False)}",
               f"Date: {time.strftime('%Y-%m-%d')}"]
        if weather:
            ctx.append(f"Weather: {weather}")
        if self.memory.facts:
            ctx.append("What you know about your owner: " + "; ".join(self.memory.facts))
        msgs = [{"role": "system", "content": persona(state) + "\n\n" + SYSTEM_RULES + "\n\n" + "\n".join(ctx)}]
        msgs += self.memory.history
        if event:
            msgs.append({"role": "user", "content": f"[event: {event}] {EVENT_HINTS.get(event, '')}"})
        else:
            msgs.append({"role": "user", "content": heard or ""})
        return msgs

    async def _complete(self, messages: list[dict]) -> str:
        body = {"model": self.model, "messages": messages, "temperature": 0.8, "max_tokens": 300}
        if self._json_mode:
            body["response_format"] = {"type": "json_object"}
        headers = {"Authorization": f"Bearer {self.api_key}"} if self.api_key else {}
        r = await self._client.post(f"{self.base_url}/chat/completions", json=body, headers=headers)
        if r.status_code == 400 and self._json_mode:
            self._json_mode = False  # some servers do not support JSON mode: the prompt still asks for JSON
            return await self._complete(messages)
        r.raise_for_status()
        return r.json()["choices"][0]["message"]["content"] or ""

    async def reply(self, heard: str | None, event: str | None, state: dict, weather: str | None) -> Reply:
        rep = None
        if event is None and not (heard or "").strip():
            return offline_reply(heard, event, state, weather)  # heard nothing: no LLM call needed
        if self.configured:
            try:
                rep = parse_reply(await self._complete(self.build_messages(heard, event, state, weather)))
            except (httpx.HTTPError, KeyError, IndexError, ValueError) as e:
                print(f"[brain] LLM failed: {e!r}")
        if rep is None:
            rep = offline_reply(heard, event, state, weather)
        if event:
            rep.action = ""  # only the owner's own words may change device settings
        if rep.remember:
            self.memory.remember(rep.remember)
        if heard and rep.source == "llm":
            self.memory.add_turn(heard, json.dumps({"face": rep.face, "line": rep.line, "action": rep.action},
                                                   ensure_ascii=False))
        return rep
