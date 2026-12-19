#!/usr/bin/env python3
"""Exercise game navigation on an isolated running EmulationStation frontend.

Prepare a NEW test directory, start ES using that directory as its home, then run:
  python3 navigation_smoke.py --prepare /tmp/es-navigation
  emulationstation --home /tmp/es-navigation --gamelist-only --windowed
  python3 navigation_smoke.py /tmp/es-navigation --keyboard

Keep ES in the foreground. Use --standalone when preparing a second fixture
to display the custom collections as systems instead of folders. --keyboard
sends input only to the focused ES window on a dedicated X11 display.
"""

import argparse
import http.client
from pathlib import Path
import sys
import time
from urllib.parse import urlencode
import uuid
import xml.etree.ElementTree as ET

from smoke import check, Journal, panel_event, request, SmokeFailure


FIRST = "invite-test-a"
SECOND = "invite-test-b"
GROUP = "invite-group"
CHILDREN = ("invite-child-c", "invite-child-d")
COLLECTION = "accepted-invitations"
SECOND_COLLECTION = "other-invitations"


def write_xml(path, root):
    ET.ElementTree(root).write(path, encoding="utf-8", xml_declaration=True)


def prepare(home, standalone):
    home.mkdir(parents=True, exist_ok=False)
    config = home / ".emulationstation"
    collections = config / "collections"
    collections.mkdir(parents=True)
    settings = ET.Element("config")
    for name in ("ExternalFrontendApi", "StartupOnGameList", "InvertButtons"):
        ET.SubElement(settings, "bool", name=name, value="true")
    for name in ("GameOptionsAtNorth", "audio.bgmusic", "SaveGamelistsOnExit", "ShowParentFolder"):
        ET.SubElement(settings, "bool", name=name, value="false")
    ET.SubElement(settings, "int", name="ScreenSaverTime", value="0")
    for name, value in {"StartupSystem": FIRST, "GamelistViewStyle": "basic", "FolderViewMode": "always",
                        "TransitionStyle": "instant", "UseCustomCollectionsSystemEx": str(not standalone).lower(),
                        "CollectionSystemsAuto": "favorites", "CollectionSystemsCustom": COLLECTION + "," + SECOND_COLLECTION}.items():
        ET.SubElement(settings, "string", name=name, value=value)
    write_xml(config / "es_settings.cfg", settings)

    inputs = ET.Element("inputList")
    keys = ET.SubElement(inputs, "inputConfig", type="keyboard", deviceName="Keyboard", deviceGUID="-1")
    for name, code in {"a": 13, "b": 27, "x": 120, "y": 121, "up": 1073741906,
                       "down": 1073741905, "left": 1073741904, "right": 1073741903}.items():
        ET.SubElement(keys, "input", name=name, type="key", id=str(code), value="1")
    write_xml(config / "es_input.cfg", inputs)

    systems = ET.Element("systemList")
    for system, games in ((FIRST, ("start.demo", "twin.demo")),
                          (SECOND, ("elsewhere.demo", "hidden.demo", "nested/twin.demo")),
                          (CHILDREN[0], ("first.demo", "twin.demo")),
                          (CHILDREN[1], ("first.demo", "twin.demo"))):
        roms = home / "roms" / system
        entry = ET.SubElement(systems, "system")
        for tag, text in {"name": system, "fullname": system, "path": roms.as_posix(),
                          "extension": ".demo", "command": "echo navigation-fixture", "platform": "nes"}.items():
            ET.SubElement(entry, tag).text = text
        if system in CHILDREN:
            ET.SubElement(entry, "group").text = GROUP
        gamelist = ET.Element("gameList")
        for filename in games:
            rom = roms / filename
            rom.parent.mkdir(parents=True, exist_ok=True)
            rom.write_bytes(b"ES navigation test fixture")
            game = ET.SubElement(gamelist, "game")
            ET.SubElement(game, "path").text = "./" + filename
            ET.SubElement(game, "name").text = "Twin" if rom.name == "twin.demo" else rom.stem
            if system == SECOND and rom.name == "twin.demo":
                ET.SubElement(game, "favorite").text = "true"
            if rom.name == "hidden.demo":
                ET.SubElement(game, "hidden").text = "true"
        write_xml(roms / "gamelist.xml", gamelist)
    # Exercise valid additional systems alongside malformed supplemental files.
    extra = ET.Element("systemList")
    for entry in list(systems):
        if entry.findtext("name") != FIRST:
            systems.remove(entry)
            extra.append(entry)
    write_xml(config / "es_systems.cfg", systems)
    (config / "es_systems_00_malformed.cfg").write_text("<systemList><system>", encoding="utf-8")
    (config / "es_systems_01_wrong_root.cfg").write_text("<invalid/>", encoding="utf-8")
    write_xml(config / "es_systems_02_navigation.cfg", extra)
    for name, path in ((COLLECTION, home / "roms" / SECOND / "nested" / "twin.demo"),
                       (SECOND_COLLECTION, home / "roms" / FIRST / "twin.demo")):
        (collections / ("custom-" + name + ".cfg")).write_text(path.as_posix() + "\n", encoding="utf-8")


def navigate(journal, body, error="", expected=None):
    target = body.get("path", body["system"])
    events = journal.command("POST", "/navigate", body, "navigate", target, error)
    result = next(ev for ev in events if ev["event"] == "command-result"
                  and ev["args"][1:] == ["navigate", target, error])
    completed = [ev for ev in events if ev["event"] == "navigation-completed"
                 and ev["args"][0] == result["args"][0]]
    if error:
        check(not completed, f"Rejected navigation announced success: {completed}")
        return events
    check(len(completed) == 1, f"Expected one completion for this request: {events}")
    actual = request("GET", "/events")["state"]["selection"]
    check(actual["args"][:len(expected)] == expected, f"Expected {expected}, got {actual}")
    check(completed[0]["args"][1:] == actual["args"] + [str(actual["sequence"])],
          f"Completion disagrees with the real frontend selection: {completed[0]}, {actual}")
    check(actual["sequence"] < completed[0]["sequence"] < result["sequence"],
          "Expected a stable selection, then completion, then the terminal result")
    started = panel_event(events, "navigation-started",
                          [result["args"][0], body["system"], body.get("collection", ""), body.get("path", "")])
    check(started["sequence"] < completed[0]["sequence"], "Navigation completed before it started")
    if "panel" in body:
        opened = panel_event(events, "panel-opened", [body["panel"]["id"]])
        check(actual["sequence"] < opened["sequence"] < completed[0]["sequence"],
              "The destination panel must open after the correct selection settles")
    return events


def panel_definition(name):
    return {"id": name, "title": "Invitation", "dock": "left",
            "view": {"id": "options", "type": "list", "children": [
                {"id": "invite", "type": "row", "label": "Accept invitation"}]},
            "actions": [{"id": "accept-invite", "scope": "invite", "button": "accept",
                         "gesture": "press", "label": "Accept"}]}


def run(home, keyboard):
    first_rom = (home / "roms" / FIRST / "twin.demo").as_posix()
    second_rom = (home / "roms" / SECOND / "nested/twin.demo").as_posix()
    initial = request("GET", "/events")
    initial_path = initial["state"]["selection"]
    check(initial_path and initial_path["args"][1] == FIRST and
          initial_path["args"][4] == (home / "roms" / FIRST / "start.demo").as_posix(),
          "Start ES with the prepared test home on its first game")
    check(request("GET", "/caps").get("FrontendNavigation") == 1, "Expected FrontendNavigation v1")
    systems = [entry["name"] for entry in request("GET", "/systems")]
    collection_host = COLLECTION if COLLECTION in systems else "collections"
    check(SECOND in systems and collection_host in systems and "favorites" in systems, "Fixture systems missing")
    if keyboard:
        keyboard.verify_focus()

    for malformed in (
        {"system": FIRST, "collection": COLLECTION},
        {"system": SECOND, "view": "system", "path": second_rom},
        {"system": FIRST, "openGameMenu": True},
    ):
        request("POST", "/navigate", 400, malformed)
    check(request("GET", "/events")["state"]["selection"] == initial_path, "Invalid request moved the selection")

    journal = Journal(7)
    navigate(journal, {"system": FIRST}, expected=["systems", FIRST, "", "", ""])
    navigate(journal, {"system": SECOND, "view": "system"}, expected=["systems", SECOND, "", "", ""])
    navigate(journal, {"system": SECOND, "view": "gamelist"}, expected=["gamelist", SECOND, ""])
    for child in CHILDREN:
        navigate(journal, {"system": child}, error="system-not-visible")
        navigate(journal, {"system": child, "view": "gamelist"}, expected=["gamelist", GROUP, "", child])
        child_rom = (home / "roms" / child / "twin.demo").as_posix()
        navigate(journal, {"system": child, "path": "twin.demo"}, expected=["gamelist", GROUP, "", child, child_rom])
    print("PASS: grouped systems share a carousel entry and open distinct child game lists with homonymous ROMs")
    first = {"system": FIRST, "path": first_rom}
    second = {"system": SECOND, "path": second_rom}
    before = ["gamelist", FIRST, "", FIRST, first_rom]
    after = ["gamelist", SECOND, "", SECOND, second_rom]
    navigate(journal, dict(second, path="./nested/twin.demo"), expected=after)
    navigate(journal, {"system": SECOND, "view": "gamelist"}, expected=["gamelist", SECOND, ""])
    root_cursor = request("GET", "/events")["state"]["selection"]["args"][4]
    check(root_cursor != second_rom, "A system's root list still shows the nested ROM")
    navigate(journal, dict(second, collection="favorites"), expected=["gamelist", "favorites", "favorites", SECOND, second_rom])
    other_host = SECOND_COLLECTION if SECOND_COLLECTION in systems else "collections"
    navigate(journal, dict(first, collection=SECOND_COLLECTION),
             expected=["gamelist", other_host, SECOND_COLLECTION, FIRST, first_rom])
    navigate(journal, first, expected=before)
    print(f"PASS: system carousel, system game list, exact nested ROM, favorite and {collection_host} collection view")

    source = panel_definition("invitation." + uuid.uuid4().hex)
    events = journal.command("POST", "/panel", source, "panel.open", source["id"])
    instance = panel_event(events, "panel-opened", [source["id"]])["sequence"]
    origin = {"id": source["id"], "instance": instance}
    if keyboard:
        from keyboard_x11 import Journal as KeyJournal
        keys = KeyJournal(source["id"])
        time.sleep(0.2)
        keyboard.tap("Return")
        keys.event("panel-input", [source["id"], "invite", "accept-invite", "press", str(instance)])

    destination = panel_definition("room." + uuid.uuid4().hex)
    selection = request("GET", "/events")["state"]["selection"]
    bad_targets = [
        ({"system": SECOND, "path": first_rom}, "game-not-found"),
        (dict(second, path=(home / "roms" / SECOND / "hidden.demo").as_posix()), "game-not-visible"),
        (dict(first, collection=COLLECTION), "game-not-in-collection"),
        (dict(second, collection="missing-navigation-collection"), "collection-not-found"),
        (dict(second, system="missing-navigation-system"), "system-not-found"),
    ]
    # A program cannot dismiss unrelated foreground UI without matching its instance.
    navigate(journal, second, error="frontend-not-ready")
    for target, reason in bad_targets:
        events = navigate(journal, dict(target, fromPanel=origin, panel=destination), error=reason)
        check(not any(e["event"] in ("panel-opened", "panel-closed") for e in events),
              f"Invalid destination replaced its invitation: {events}")
        check(request("GET", "/events")["state"]["selection"] == selection,
              f"Invalid destination changed the selection: {target}")
    navigate(journal, dict(second, fromPanel=dict(origin, instance=instance + 1)), error="source-panel-changed")
    journal.command("PATCH", f"/panel/{source['id']}?instance={instance}", {"keepalive": True}, "panel.patch", source["id"])
    print("PASS: wrong source, hidden game, non-member, missing system/collection and stale invitation preserve the original")

    events = navigate(journal, dict(second, collection=COLLECTION, openGameMenu=True, panel=destination, fromPanel=origin),
                      expected=["gamelist", collection_host, COLLECTION, SECOND, second_rom])
    closed = [e for e in events if e["event"] == "panel-closed" and e["args"][:2] == [source["id"], str(instance)]]
    opened = panel_event(events, "panel-opened", [destination["id"]])
    state = request("GET", "/events")["state"]
    menu = state["gameMenu"]
    check(len(closed) == 1 and closed[0]["sequence"] < menu["sequence"] < opened["sequence"], "Unexpected host/dock order")
    check(menu["args"] == [SECOND, second_rom, str(state["selection"]["sequence"])], "Wrong ROM in destination menu")
    print("PASS: accepted invitation moves to its ROM in the requested collection, then opens the game's menu and dock")

    if keyboard:
        keys = KeyJournal(destination["id"])
        keyboard.tap("Left")
        keyboard.tap("Return")
        keys.event("panel-input", [destination["id"], "invite", "accept-invite", "press", str(opened["sequence"])])
    events = navigate(journal, {"system": SECOND, "panel": source,
                                "fromPanel": {"id": destination["id"], "instance": opened["sequence"]}},
                      expected=["systems", SECOND, "", "", ""])
    panel_event(events, "game-options-closed", [str(menu["sequence"])])
    check(not request("GET", "/events")["state"]["gameMenu"], "Previous game's options remained open on the carousel")
    carousel_panel = panel_event(events, "panel-opened", [source["id"]])
    journal.command("DELETE", f"/panel/{source['id']}?instance={carousel_panel['sequence']}", None,
                    "panel.close", source["id"])
    print("PASS: navigation from a game-menu dock closes the old menu and opens a panel on the system carousel")
    if keyboard:
        navigate(journal, second, expected=after)
        interrupt_navigation(keyboard, first, source, destination)

    final = request("GET", "/events?" + urlencode({"after": initial["latest"], "epoch": initial["epoch"]}))
    check(not final["reset"] and not any(e["event"] in ("game-launch-requested", "game-launching", "game-process-starting")
                                        for e in final["events"]), "Navigation launched an emulator")


def interrupt_navigation(keyboard, first, source, destination):
    from keyboard_x11 import Journal as KeyJournal

    journal = Journal(7)
    events = journal.command("POST", "/panel", source, "panel.open", source["id"])
    instance = panel_event(events, "panel-opened", [source["id"]])["sequence"]
    keys = KeyJournal(source["id"])
    body = dict(first, fromPanel={"id": source["id"], "instance": instance}, panel=destination)
    req_id = str(request("POST", "/navigate", 202, body)["requestId"])
    other_id = str(request("POST", "/navigate", 202, {"system": SECOND})["requestId"])
    keys.event("navigation-started", [req_id, first["system"], "", first["path"]])
    keyboard.tap("Down")
    keys.event("command-result", [req_id, "navigate", first["path"], "navigation-interrupted"])
    keys.event("command-result", [other_id, "navigate", SECOND, "navigation-busy"])
    time.sleep(0.2)
    keys.poll()
    check(not any(e["event"] == "panel-opened" and e["args"] == [destination["id"]] for e in keys.log),
          "An interrupted navigation opened its destination panel")
    print("PASS: keyboard input during navigation cancels the deferred panel")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("home", type=Path)
    parser.add_argument("--prepare", action="store_true")
    parser.add_argument("--standalone", action="store_true")
    parser.add_argument("--keyboard", action="store_true")
    args = parser.parse_args()
    try:
        if args.prepare:
            prepare(args.home.resolve(), args.standalone)
        elif args.keyboard:
            from keyboard_x11 import Keyboard
            device = Keyboard()
            try:
                run(args.home.resolve(), device)
            finally:
                device.close()
        else:
            run(args.home.resolve(), None)
    except (SmokeFailure, OSError, ValueError, KeyError, http.client.HTTPException) as e:
        sys.exit(f"FAIL: {e}")
