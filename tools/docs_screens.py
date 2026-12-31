#!/usr/bin/env python3
"""Refreshes docs/screens from simulator PNGs (run tools/sim_to_png.py first).

Usage: python3 tools/docs_screens.py APP_DIR ROBOT_DIR FACES_DIR
  APP_DIR   PNGs of `bota_sim DIR app`
  ROBOT_DIR PNGs of `bota_sim DIR robot`
  FACES_DIR PNGs of `bota_sim DIR faces`
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT = Path(__file__).resolve().parent.parent / "docs" / "screens"
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
BG = (14, 14, 18)
TILE = 303

SCREENS = {  # docs name -> app shot, in overview order
    "home": "app_01_home",
    "today": "app_43_today",
    "phone_list": "app_31_phone_list",
    "quick_panel": "app_36_quick_panel",
    "all_tools": "app_37_all_tools",
    "notification": "app_30_notification",
    "call": "app_32_call",
    "timer_run": "app_12_timer_run",
    "stopwatch": "app_38_stopwatch",
    "calendar": "app_39_calendar",
    "alarm": "app_14_alarm",
    "music": "app_33_music",
    "voice": "app_47_voice",
    "focus": "app_13_pomodoro",
    "nav": "app_57_nav_right",
    "angle": "app_53_angle_exact",
    "reps": "app_54_reps",
    "level": "app_45_level",
    "learn": "app_20_learn",
    "emoji": "app_31b_emoji_open",
    "thinking": "app_23a_thinking_book",
    "ai_reply": "app_24_ai_reply",
    "card": "app_41_card",
    "pairing": "app_34_pairing",
    "dock": "app_48_dock",
}

CHARACTERS = [("camel", "Мейірімді"), ("foal", "Жүйрік"), ("snow_leopard", "Сабырлы"), ("eagle", "Батыл"), ("fox", "Қу")]
FACES = [("face_01_happy", "Қуанышты"), ("face_02_love", "Ғашық"), ("face_03_surprised", "Таң қалды"),
         ("face_06_angry", "Ашулы"), ("face_08_sleeping", "Ұйықтап жатыр")]


def tile(path: Path, size: int) -> Image.Image:
    return Image.open(path).convert("RGBA").resize((size, size), Image.LANCZOS)


def main() -> None:
    app, robot, faces = (Path(a) for a in sys.argv[1:4])
    OUT.mkdir(parents=True, exist_ok=True)

    tiles = []
    for name, shot in SCREENS.items():
        im = tile(app / f"{shot}.png", TILE)
        im.save(OUT / f"{name}.png")
        tiles.append(im)
    cols = 4
    rows = (len(tiles) + cols - 1) // cols
    sheet = Image.new("RGB", (cols * TILE, rows * TILE), BG)
    for i, im in enumerate(tiles):
        sheet.paste(im, ((i % cols) * TILE, (i // cols) * TILE), im)
    sheet.save(OUT / "overview.png")

    t, cap_h, pad = 220, 40, 10
    f = ImageFont.truetype(FONT, 20)
    rows = [[(robot / f"robot_{n}.png", c) for n, c in CHARACTERS], [(faces / f"{n}.png", c) for n, c in FACES]]
    sheet = Image.new("RGB", (len(CHARACTERS) * (t + pad) + pad, len(rows) * (t + cap_h + pad)), BG)
    d = ImageDraw.Draw(sheet)
    for i, row in enumerate(rows):
        for j, (path, cap) in enumerate(row):
            im = tile(path, t)
            x, y = pad + j * (t + pad), pad + i * (t + cap_h + pad)
            sheet.paste(im, (x, y), im)
            d.text((x + t // 2, y + t + cap_h // 2), cap, font=f, fill=(210, 210, 220), anchor="mm")
    sheet.save(OUT / "robot.png")
    print("updated", OUT)


if __name__ == "__main__":
    main()
