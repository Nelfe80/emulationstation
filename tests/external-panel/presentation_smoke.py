#!/usr/bin/env python3
"""Exercise passive overlays and launch/result scenes on an isolated ES X11 instance.

Prepare a new test home with --prepare, start ES there with --gamelist-only,
then run this script with the same home. Only the fixture's recording program
may run as the configured emulator. Requires XTEST and ImageMagick's import.
"""
import argparse
import io
import json
from pathlib import Path
import shlex
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

from PIL import Image
from keyboard_x11 import Keyboard, Journal as EventJournal
from navigation_smoke import FIRST, prepare as prepare_navigation, write_xml
from smoke import Journal, SmokeFailure, check, request


def prepare(home):
    prepare_navigation(home, standalone=False)
    config = home / ".emulationstation" / "es_systems.cfg"
    launcher = home / "fixture-launcher.py"
    launcher.write_text(
        "import json, sys, time\n"
        "from pathlib import Path\n"
        "with Path(__file__).with_name('launches.jsonl').open('a') as out:\n"
        "    print(json.dumps(sys.argv[1:]), file=out)\n"
        "time.sleep(0.3)\n", encoding="utf-8")
    systems = ET.parse(config).getroot()
    for item in systems.findall("system"):
        item.find("command").text = shlex.join([sys.executable, str(launcher)]) + ' %ROM% "%SYSTEM%"'
    # Two distinct shipped fonts make a role-only PATCH observable in the captured glyphs.
    theme = """<theme><formatVersion>7</formatVersion><view name="menu">
        <menuText name="menutitle"><fontPath>:/Rubik-Regular.ttf</fontPath></menuText>
        <menuText name="menutext"><fontPath>:/ubuntu_condensed.ttf</fontPath></menuText>
        </view></theme>"""
    for item in systems.findall("system"):
        (Path(item.findtext("path")) / "theme.xml").write_text(theme, encoding="utf-8")
    write_xml(config, systems)


def eventually(read, description, seconds=8):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        value = read()
        if value:
            return value
        time.sleep(.07)
    raise SmokeFailure(description)


def capture():
    image = subprocess.check_output(["import", "-window", "root", "-depth", "8", "png:-"])
    return Image.open(io.BytesIO(image)).convert("RGB")


def frame_contains(color):
    pixels = capture()
    return dict((rgb, count) for count, rgb in pixels.getcolors(pixels.width * pixels.height)).get(color, 0) > 500


def font_pixels():
    # Marker color appears only on our title. Compare its shape independently of the game list.
    image = capture()
    return {i for i, rgb in enumerate(image.getdata()) if rgb == (19, 226, 250)}


def selected():
    state = request("GET", "/events")["state"]
    if state["availability"] and state["availability"]["event"] == "frontend-ready":
        return state["selection"]


def event_since(journal, name, prefix, after):
    journal.poll()
    return next((e for e in journal.log if e["sequence"] > after and
                 e["event"] == name and e["args"][:len(prefix)] == prefix), None)


def layout(color, font_role=None):
    result = {"elements": [
        {"type": "rect", "id": "background", "x": .2, "y": .1, "w": .3, "h": .2, "color": color},
        {"type": "text", "id": "name", "x": .2, "y": .3, "w": .4, "h": .1, "text": "Player MW81", "fontSize": .063, "color": "13E2FAFF"},
        {"type": "gauge", "id": "progress", "x": .2, "y": .45, "w": .3, "h": .05, "value": .5}
    ]}
    if font_role is not None:
        result["elements"][1]["fontRole"] = font_role
    return result


def run(home):
    system = ET.parse(home / ".emulationstation" / "es_systems.cfg")
    expected_command = shlex.join([sys.executable, str(home / "fixture-launcher.py")]) + ' %ROM% "%SYSTEM%"'
    check(all(item.text == expected_command for item in system.findall("system/command")),
          "Prepare an isolated home with presentation_smoke.py --prepare")
    initial = eventually(selected, "ES is not ready")
    check(initial["args"][3] == FIRST and Path(initial["args"][4]).is_relative_to(home / "roms"),
          "ES must be displaying the disposable presentation fixture")
    launches = home / "launches.jsonl"
    initial_runs = len(launches.read_text().splitlines()) if launches.exists() else 0
    keyboard = Keyboard()
    try:
        keyboard.verify_focus()
        caps = request("GET", "/caps")
        for key in ("PresentationOverlay", "PresentationScene", "ThemeDataBindings"):
            check(caps.get(key) == 1, "Missing capability " + key)

        check(caps.get("PresentationMenuFonts") is True, "Missing optional menu font support")
        for role in ("unknown", "", "art/fonts/title.ttf", 1):
            request("POST", "/overlay", 400, {"id": "invalid-role", "layout": layout("59C73BFF", role)})

        journal = Journal(9)
        events = EventJournal("presentation")
        overlay = {"id": "badge", "layout": layout("59C73BFF", "title"), "leaseSeconds": 10}
        opened = journal.command("POST", "/overlay", overlay, "overlay.open", "badge")
        badge = next(e["sequence"] for e in opened if e["event"] == "overlay-opened")
        eventually(lambda: frame_contains((89,199,59)), "Passive overlay not rendered")
        keyboard.tap("Down")
        def moved():
            current = selected()
            return current if current and current["sequence"] != initial["sequence"] else None
        eventually(moved, "An overlay took input away from the game list")
        overlay_url = "/overlay/badge?instance=" + str(badge)
        title_shape = eventually(lambda: font_pixels() or None, "The title glyphs were not drawn")
        journal.command("PATCH", overlay_url, {"layout": layout("59C73BFF", "body")}, "overlay.patch", "badge")
        def body_changed():
            body_shape = font_pixels()
            return body_shape and len(title_shape ^ body_shape) > 20
        eventually(body_changed, "Changing only fontRole did not redraw the title with the menu body font")
        journal.command("PATCH", overlay_url, {"layout": layout("E531A6FF")}, "overlay.patch", "badge")
        eventually(lambda: frame_contains((229,49,166)), "Overlay replacement was not drawn")
        journal.command("DELETE", overlay_url, None, "overlay.close", "badge")
        eventually(lambda: not frame_contains((229,49,166)), "Closed overlay remained visible")
        reopened = journal.command("POST", "/overlay", overlay, "overlay.open", "badge")
        replacement = next(e["sequence"] for e in reopened if e["event"] == "overlay-opened")
        journal.command("DELETE", overlay_url, None, "overlay.close", "badge", "overlay-not-found")
        journal.command("DELETE", f"/overlay/badge?instance={replacement}", None, "overlay.close", "badge")
        print("PASS: overlay pixels, update, removal, stale instance, and input to the game list")

        # Use an exact known game after the cursor movement (the cursor may be a folder).
        rom = (home / "roms" / FIRST / "start.demo").as_posix()
        journal.command("POST", "/navigate", {"system": FIRST, "path": rom}, "navigate", rom)
        seq = eventually(selected, "Target game unavailable")["sequence"]
        before = {"id":"match", "phase":"before-launch", "selectionSequence":seq,
                  "layout":layout("59C73BFF"), "actions":[{"id":"play","label":"Play"}]}
        def open_scene(definition):
            opened = journal.command("POST", "/scene", definition, "scene.open", definition["id"])
            instance = next(e["sequence"] for e in opened if e["event"] == "scene-opened")
            eventually(lambda: event_since(events, "scene-presented", [definition["id"],str(instance)], instance),
                       "Scene not presented")
            return instance

        def play(name, instance):
            url = "/scene/" + name + "/launch?instance=" + str(instance)
            journal.command("POST", url, None, "scene.launch", name)
            session = eventually(lambda: event_since(events, "game-launching", [rom, FIRST], instance),
                                 "No native launch")
            sid = str(session["sequence"])
            eventually(lambda: event_since(events,"frontend-restored",[sid,rom,FIRST],instance),
                       "ES did not restore this session", 15)
            ordered = [e["event"] for e in events.log if e["args"][:1] == [sid] and
                       e["event"] in ("game-process-starting","game-process-exited","frontend-restored")]
            check(ordered == ["game-process-starting","game-process-exited","frontend-restored"],str(ordered))
            return session["sequence"]

        cancelled = open_scene(before)
        keyboard.tap("Escape")
        eventually(lambda: event_since(events, "scene-closed", ["match", str(cancelled), "back"], cancelled),
                   "Back did not dismiss the scene")
        first_instance = open_scene(before)
        journal.command("POST", f"/scene/match/launch?instance={cancelled}", None,
                        "scene.launch", "match", "scene-not-found")
        eventually(lambda: frame_contains((89,199,59)), "Scene not drawn")
        time.sleep(.18)
        keyboard.tap("Return")
        eventually(lambda: event_since(events,"scene-action",["match","play",str(first_instance)],first_instance),
                   "Action did not identify the selected choice and scene")
        check((len(launches.read_text().splitlines()) if launches.exists() else 0) == initial_runs,
              "Selecting an action launched before the client released the scene")
        session = play("match", first_instance)
        later_selection = eventually(selected, "Game list not restored")["sequence"]
        journal.command("POST", f"/scene/match/launch?instance={first_instance}", None,
                        "scene.launch", "match", "scene-not-found")
        result = dict(before,phase="result",id="score",selectionSequence=later_selection,
                      session=session,actions=[{"id":"again","label":"Play again"}])
        stale = dict(result,session=session+1)
        journal.command("POST","/scene",stale,"scene.open","score","session-changed")
        result_instance = open_scene(result)
        keyboard.tap("Return")
        eventually(lambda: event_since(events,"scene-action",["score","again",str(result_instance)],result_instance),
                   "Missing result action")
        play("score", result_instance)
        eventually(selected, "Game list not restored after rematch")
        outcomes = [json.loads(line) for line in launches.read_text().splitlines()][initial_runs:]
        check(outcomes == [[rom,FIRST],[rom,FIRST]], "Incorrect emulator command count or arguments: " + str(outcomes))
        print("PASS: selected ROM, explicit launch, native process lifecycle, result session and single rematch")
    finally:
        keyboard.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("home", type=Path)
    parser.add_argument("--prepare", action="store_true")
    args = parser.parse_args()
    try:
        (prepare if args.prepare else run)(args.home.resolve())
    except (SmokeFailure,OSError,ValueError) as exc:
        sys.exit("FAIL: " + str(exc))
