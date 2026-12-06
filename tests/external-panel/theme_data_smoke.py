#!/usr/bin/env python3
"""Visual test of an opt-in theme data binding on a disposable ES installation.

Prepare with --prepare HOME, launch ES --home HOME --windowed --gamelist-only
on an isolated X11 display, and run this script again with HOME. Capturing the
focused ES window uses ImageMagick's import, xdotool and Pillow.
"""

import argparse
from io import BytesIO
from pathlib import Path
import subprocess
import time

from navigation_smoke import FIRST, prepare
from smoke import Journal, check, request


THEME = """<theme>
  <formatVersion>7</formatVersion>
  <view name="basic,system">
    <rectangle name="roomBadge" extra="true">
      <pos>0.58 0.24</pos><size>0.24 0.14</size><color>F01169</color>
      <visible>{external:room.visible}</visible><zIndex>80</zIndex>
    </rectangle>
    <text name="roomTitle" extra="true">
      <pos>0.54 0.46</pos><size>0.40 0.18</size><fontSize>0.08</fontSize>
      <text>{external:room.title}</text><color>11FFF1</color><zIndex>81</zIndex>
    </text>
  </view>
</theme>
"""


def prepare_theme(home):
    prepare(home, False)
    (home / "roms" / FIRST / "theme.xml").write_text(THEME, encoding="utf-8")


def render(window):
    from PIL import Image
    image = Image.open(BytesIO(subprocess.check_output(
        ["import", "-window", window, "-depth", "8", "png:-"]))).convert("RGB")
    badge = 0
    mask = bytearray()
    pixels = iter(image.crop((image.width // 2, 0, image.width, image.height)).tobytes())
    for red, green, blue in zip(pixels, pixels, pixels):
        if red > 180 and green < 60 and 65 < blue < 145:
            badge += 1
        mask.append(int(red < 80 and green > 170 and blue > 170))
    return badge > 100, bytes(mask)


def wait_render(window, badge, text, reference=None):
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        shown, glyphs = render(window)
        if shown == badge and (glyphs.count(1) > 15) == text and (reference is None or glyphs == reference):
            return glyphs
        time.sleep(0.05)
    raise AssertionError("Theme badge or text did not reach its expected state")


def run(home):
    journal = Journal(6)
    window = subprocess.check_output(["xdotool", "getwindowfocus"], text=True).strip()
    check("emulationstation" in subprocess.check_output(["xprop", "-id", window, "WM_CLASS"], text=True).lower(),
          "Focus ES on the isolated X11 display")
    check(request("GET", "/caps").get("ThemeDataBindings") == 1, "Capability missing")
    selection = request("GET", "/events")["state"]["selection"]
    check(selection["args"][4] == (home / "roms" / FIRST / "start.demo").as_posix(),
          "Start ES with the prepared disposable home on its first game")
    sequence = selection["sequence"]

    def replace(values, scope=None, error=""):
        body = {"values": values}
        if scope is not None:
            body["selectionSequence"] = scope
        journal.command("POST", "/theme-data", body, "theme-data", str(scope) if scope is not None else "global", error)

    wait_render(window, False, False)
    replace({"room.visible": True, "room.title": "42"})
    global_text = wait_render(window, True, True)
    replace({"room.title": 42}, sequence)
    wait_render(window, True, True, global_text)
    replace({"room.title": "WIDE", "room.visible": False}, sequence)
    local_text = wait_render(window, False, True)
    check(local_text != global_text, "Text snapshot did not change the rendered glyphs")
    for invalid in ({"values": {"room.title": "partial", "other": ["bad"]}},
                    {"values": {"bad name": 1}}, {"values": {"too.long": "x" * 1025}},
                    {"values": {}, "selectionSequence": 0}):
        request("POST", "/theme-data", 400, invalid)
    wait_render(window, False, True, local_text)
    other_rom = (home / "roms" / FIRST / "twin.demo").as_posix()
    journal.command("POST", "/navigate", {"system": FIRST, "path": other_rom}, "navigate", other_rom)
    wait_render(window, True, True, global_text)
    replace({"room.title": "obsolete"}, sequence, "selection-changed")
    wait_render(window, True, True, global_text)
    replace({})
    wait_render(window, False, False)
    journal.command("POST", "/navigate", {"system": FIRST, "view": "system"}, "navigate", FIRST)
    sequence = request("GET", "/events")["state"]["selection"]["sequence"]
    replace({"room.title": "SYSTEM", "room.visible": True}, sequence)
    wait_render(window, True, True)
    replace({}, sequence)
    wait_render(window, False, False)
    print("PASS: live game and system theme rendering, numeric text, visibility, "
          "atomic rejection, scoped fallback and stale sequence")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("home", type=Path)
    parser.add_argument("--prepare", action="store_true")
    args = parser.parse_args()
    if args.prepare:
        prepare_theme(args.home.resolve())
    else:
        run(args.home.resolve())
