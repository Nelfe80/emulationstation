#!/usr/bin/env python3
"""Exercise a native waiting panel, without joining a real room.

Use a disposable ES game list on a dedicated X11 display, with a selected
ROM, ExternalFrontendApi enabled, keyboard mappings as in keyboard_x11.py,
and screensaver/sleep disabled for the test. The idle period exceeds 45 s.
Run: python3 tests/external-panel/room_wait_smoke.py
"""

import argparse
import sys
import time
import uuid

from keyboard_x11 import Journal, Keyboard
from smoke import check, request, SmokeFailure


def run(keyboard):
    panel = "waiting-test." + uuid.uuid4().hex
    journal = Journal(panel)
    keyboard.verify_focus()
    snapshot = request("GET", "/events")["state"]
    selection = snapshot["selection"]
    check(selection and snapshot["gameMenu"] is None, "Start in a settled game list without a menu")
    definition = {
        "id": panel, "title": "Waiting", "dock": "left", "leaseSeconds": 10,
        "selectionSequence": selection["sequence"], "focusId": "seat",
        "view": {"id": "room", "type": "list", "children": [
            {"id": "seat", "type": "row", "label": "Waiting for another player"}]},
        "actions": [{"id": "inspect", "button": "x", "gesture": "press", "label": "Inspect"}],
    }
    instance = None
    try:
        journal.command("POST", "/panel", definition, "panel.open")
        instance = str(journal.event("panel-opened", [panel])["sequence"])
        path = f"/panel/{panel}?instance={instance}"
        start = len(journal.log)
        deadline = time.monotonic() + 50
        while time.monotonic() < deadline:
            time.sleep(min(2, max(0, deadline - time.monotonic())))
            journal.command("PATCH", path, {"keepalive": True}, "panel.patch")
            check(not any(e["event"] == "panel-closed" and e["args"][:1] == [panel]
                          for e in journal.log[start:]), "The waiting panel closed while idle")
        keyboard.verify_focus()
        keyboard.tap("x")
        journal.event("panel-input", [panel, "seat", "inspect", "press", instance], start)
        start = len(journal.log)
        keyboard.tap("Escape")
        journal.event("panel-closed", [panel, instance, "back"], start)
        instance = None
        time.sleep(0.35)
        journal.poll()
        closes = [e for e in journal.log[start:] if e["event"] == "panel-closed" and e["args"][:1] == [panel]]
        check(len(closes) == 1, "Back must close the waiting panel exactly once")
        current = request("GET", "/events")["state"]["selection"]
        check(current and current["args"] == selection["args"], "Back also changed the underlying selection")
        print("PASS: idle with keepalives, retained input, one native Back, unchanged game selection")
    finally:
        if instance is not None:
            try:
                journal.command("DELETE", f"/panel/{panel}?instance={instance}", None, "panel.close")
            except (SmokeFailure, OSError, ValueError, KeyError) as error:
                print(f"Cleanup: {error}", file=sys.stderr)


if __name__ == "__main__":
    argparse.ArgumentParser(description=__doc__).parse_args()
    try:
        keyboard = Keyboard()
        try:
            run(keyboard)
        finally:
            keyboard.close()
    except (SmokeFailure, OSError, ValueError, KeyError) as error:
        sys.exit(f"FAIL: {error}")
