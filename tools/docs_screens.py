#!/usr/bin/env python3
"""Refreshes docs/screens from simulator PNGs (run tools/sim_to_png.py first).

Usage: python3 tools/docs_screens.py APP_DIR ROBOT_DIR
  APP_DIR   PNGs of `bota_sim DIR app`
  ROBOT_DIR PNGs of `bota_sim DIR robot`
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

OUT = Path(__file__).resolve().parent.parent / "docs" / "screens"
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
BG = (14, 14, 18)
TILE = 303

SCREENS = {  # docs name -> app shot, in overview order
    "home": "app_03_home",
    "pet": "app_06_care",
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
    "game_simon": "app_20_game_simon",
    "ai_reply": "app_24_ai_reply",
    "card": "app_41_card",
    "pairing": "app_34_pairing",
    "dock": "app_48_dock",
}

PERSONALITIES = [("0kind", "Мейірімді"), ("1swift", "Жүйрік"), ("2calm", "Сабырлы"),
                 ("3brave", "Батыл"), ("4sly", "Қу")]
FACES = [("00_idle", "Тыныш"), ("01_happy", "Қуанышты"), ("02_love", "Ғашық"),
         ("03_surprised", "Таң қалды"), ("06_angry", "Ашулы"), ("08_sleeping", "Ұйықтап жатыр")]


def tile(path: Path, size: int) -> Image.Image:
    return Image.open(path).convert("RGBA").resize((size, size), Image.LANCZOS)


def main() -> None:
    app, robot = Path(sys.argv[1]), Path(sys.argv[2])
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

    t, label_w, head_h, pad = 170, 150, 40, 8
    f = ImageFont.truetype(FONT, 18)
    w = label_w + len(FACES) * (t + pad)
    h = head_h + len(PERSONALITIES) * (t + pad) + t + head_h + pad
    sheet = Image.new("RGB", (w, h), BG)
    d = ImageDraw.Draw(sheet)
    for j, (_, cap) in enumerate(FACES):
        d.text((label_w + j * (t + pad) + t // 2, head_h // 2), cap, font=f, fill=(200, 200, 210), anchor="mm")
    for i, (pid, cap) in enumerate(PERSONALITIES):
        y = head_h + i * (t + pad)
        d.text((label_w - 12, y + t // 2), cap, font=f, fill=(230, 230, 240), anchor="rm")
        for j, (fid, _) in enumerate(FACES):
            im = tile(robot / f"robot_{pid}_{fid}.png", t)
            sheet.paste(im, (label_w + j * (t + pad), y), im)
    y = head_h + len(PERSONALITIES) * (t + pad)
    for j, (shot, cap) in enumerate([("robot_box", "Қорап"), ("robot_legend", "Аңыз")]):
        im = tile(robot / f"{shot}.png", t)
        sheet.paste(im, (label_w + j * (t + pad), y), im)
        d.text((label_w + j * (t + pad) + t // 2, y + t + head_h // 2), cap, font=f, fill=(200, 200, 210), anchor="mm")
    sheet.save(OUT / "robot.png")
    print("updated", OUT)


if __name__ == "__main__":
    main()
