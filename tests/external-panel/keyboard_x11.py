#!/usr/bin/env python3
"""Exercise native game-menu docking with keyboard events on a dedicated X11 display.

Run python3 tests/external-panel/keyboard_x11.py on the same host as ES with
DISPLAY and, if required, XAUTHORITY set. The test uses libX11 and libXtst.
Select a game, focus the ES window, enable ExternalFrontendApi, and set
GameOptionsAtNorth=false. Map Return to confirm, Escape to Back, the arrows
to directions and the x/y keys to their corresponding controller buttons.
The test holds keys on the focused display. A private Xvfb session works.
"""

import argparse
import copy
from ctypes import CDLL, POINTER, Structure, byref, string_at, c_char_p, c_int, c_uint, c_ulong, c_void_p
import sys
import time
from urllib.parse import urlencode
import uuid

from smoke import check, request, SmokeFailure


class XClassHint(Structure):
    _fields_ = [("res_name", c_void_p), ("res_class", c_void_p)]


class Keyboard:
    def __init__(self):
        self.x11 = CDLL("libX11.so.6")
        self.xtst = CDLL("libXtst.so.6")
        self.x11.XOpenDisplay.argtypes = [c_char_p]
        self.x11.XOpenDisplay.restype = c_void_p
        self.x11.XCloseDisplay.argtypes = [c_void_p]
        self.x11.XGetInputFocus.argtypes = [c_void_p, POINTER(c_ulong), POINTER(c_int)]
        self.x11.XGetClassHint.argtypes = [c_void_p, c_ulong, POINTER(XClassHint)]
        self.x11.XFree.argtypes = [c_void_p]
        self.x11.XStringToKeysym.argtypes = [c_char_p]
        self.x11.XStringToKeysym.restype = c_ulong
        self.x11.XKeysymToKeycode.argtypes = [c_void_p, c_ulong]
        self.x11.XKeysymToKeycode.restype = c_uint
        self.x11.XSync.argtypes = [c_void_p, c_int]
        self.xtst.XTestFakeKeyEvent.argtypes = [c_void_p, c_uint, c_int, c_ulong]
        self.display = self.x11.XOpenDisplay(None)
        check(self.display, "Cannot open X11 display. Check DISPLAY and XAUTHORITY.")

    def verify_focus(self):
        window, revert = c_ulong(), c_int()
        self.x11.XGetInputFocus(self.display, byref(window), byref(revert))
        check(window.value > 1, "Focus the ES window on the test display before starting.")
        hint = XClassHint()
        check(self.x11.XGetClassHint(self.display, window, byref(hint)), "Focused X11 window has no WM_CLASS.")
        try:
            classes = [string_at(value).lower() for value in (hint.res_name, hint.res_class) if value]
            check(b"emulationstation" in classes, "The focused X11 window must be EmulationStation.")
        finally:
            for value in (hint.res_name, hint.res_class):
                if value:
                    self.x11.XFree(value)

    def key(self, name, pressed):
        symbol = self.x11.XStringToKeysym(name.encode("ascii"))
        code = self.x11.XKeysymToKeycode(self.display, symbol)
        check(code and self.xtst.XTestFakeKeyEvent(self.display, code, int(pressed), 0),
              f"XTEST could not send {name}")
        self.x11.XSync(self.display, 0)

    def tap(self, name):
        self.key(name, True)
        try:
            time.sleep(0.07)
        finally:
            self.key(name, False)
        time.sleep(0.08)

    def close(self):
        self.x11.XCloseDisplay(self.display)


class Journal:
    def __init__(self, panel):
        state = request("GET", "/events")
        self.epoch = state["epoch"]
        self.after = state["latest"]
        self.log = []
        self.panel = panel
        selection = state["state"]["selection"]
        check(selection and selection["args"][:1] == ["gamelist"], "Select a game in ES before starting.")

    def poll(self):
        query = urlencode({"after": self.after, "epoch": self.epoch})
        response = request("GET", "/events?" + query)
        check(not response["reset"], "The event journal reset during the X11 test.")
        self.after = response["latest"]
        self.log.extend(response["events"])

    def event(self, name, args=None, start=0):
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            self.poll()
            for event in self.log[start:]:
                if event["event"] == name and (args is None or event["args"] == args):
                    return event
            time.sleep(0.05)
        raise SmokeFailure(f"Missing {name} {args!r}. Events observed: {self.log[start:]!r}")

    def command(self, method, path, body, operation, error=""):
        start = len(self.log)
        request_id = request(method, path, 202, body)["requestId"]
        self.event("command-result", [str(request_id), operation, self.panel, error], start)


def run(keyboard):
    panel = "keyboard-test." + uuid.uuid4().hex
    journal = Journal(panel)
    keyboard.verify_focus()
    keyboard.key("Return", True)
    try:
        opened = journal.event("game-options-opened")
    finally:
        keyboard.key("Return", False)
    game = opened["sequence"]
    selection = int(opened["args"][2])
    check(game > 0 and selection > 0, "Expected a game menu and a stable game selection")
    definition = {
        "id": panel, "title": "Game side panel", "dock": "left", "widthPercent": 44,
        "gameMenuInstance": game, "selectionSequence": selection, "focusId": "ada",
        "view": {"id": "scores", "type": "list", "cells": ["Score"], "children": [
            {"id": "team", "type": "group", "label": "Players", "children": [
                {"id": "ada", "type": "row", "label": "Ada", "cells": ["5200"], "children": [
                    {"id": "history", "type": "detail", "children": [
                        {"id": "time", "type": "field", "label": "Run", "cells": ["3:10"]}]}]},
                {"id": "sam", "type": "row", "label": "Sam", "cells": ["4800"]}]}]},
        "actions": [
            {"id": "follow", "scope": "scores", "button": "x", "gesture": "press", "label": "Follow"},
            {"id": "launch", "scope": "scores", "button": "y", "gesture": "press", "label": "Launch"},
            {"id": "inspect", "scope": "scores", "button": "y", "gesture": "hold", "holdMs": 600, "label": "Details"},
        ]}
    stale = dict(definition, gameMenuInstance=game + 100)
    journal.command("POST", "/panel", stale, "panel.open", "game-menu-changed")
    journal.command("POST", "/panel", definition, "panel.open")
    instance = str(journal.event("panel-opened", [panel])["sequence"])
    journal.event("game-options-focus", [str(game), "menu"])
    time.sleep(0.3)
    keyboard.tap("Left")
    journal.event("game-options-focus", [str(game), "panel"])
    keyboard.tap("x")
    journal.event("panel-input", [panel, "ada", "follow", "press", instance])
    keyboard.tap("y")
    journal.event("panel-input", [panel, "ada", "launch", "press", instance])

    mark = len(journal.log)
    keyboard.key("y", True)
    try:
        view = copy.deepcopy(definition["view"])
        rows = view["children"][0]["children"]
        rows.reverse()
        rows[1]["cells"][0] = "5300"
        time.sleep(0.2)
        patch = {"view": view, "actions": definition["actions"]}
        journal.command("PATCH", f"/panel/{panel}?instance={instance}", patch, "panel.patch")
        journal.event("panel-input", [panel, "ada", "inspect", "hold", instance], mark)
    finally:
        keyboard.key("y", False)
    time.sleep(0.12)
    journal.poll()
    inputs = [e["args"] for e in journal.log[mark:] if e["event"] == "panel-input" and e["args"][:1] == [panel]]
    check(inputs == [[panel, "ada", "inspect", "hold", instance]], f"Unexpected hold/release events: {inputs!r}")

    keyboard.tap("Return")
    journal.event("panel-focus", [panel, "time", instance])
    keyboard.tap("Escape")
    journal.event("panel-focus", [panel, "ada", instance])
    mark = len(journal.log)
    keyboard.tap("Right")
    journal.event("game-options-focus", [str(game), "menu"], mark)
    keyboard.tap("Escape")
    journal.event("panel-closed", [panel, instance, "removed"], mark)
    journal.event("game-options-closed", [str(game)], mark)
    print("PASS: game menu host, focus handoff, scoped press/hold during snapshot,"
          " nested detail Back and matching host/dock closure")


if __name__ == "__main__":
    argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter).parse_args()
    try:
        keyboard = Keyboard()
        try:
            run(keyboard)
        finally:
            keyboard.close()
    except (SmokeFailure, OSError, ValueError, KeyError) as error:
        sys.exit(f"FAIL: {error}")
