#!/usr/bin/env python3
"""Exercise the native panel API on a running local EmulationStation frontend.

Enable ExternalFrontendApi and the HTTP server, select a game and leave ES in
the foreground. Run from a second terminal: python3 tests/external-panel/smoke.py
"""

import argparse
import copy
import http.client
import json
import sys
import time
import uuid
from pathlib import Path
from urllib.parse import urlencode


class SmokeFailure(Exception):
    pass


def check(condition, message):
    if not condition:
        raise SmokeFailure(message)


def request(method, path, status=200, body=None):
    connection = http.client.HTTPConnection("127.0.0.1", 1234, timeout=5)
    try:
        payload = None if body is None else json.dumps(body).encode("utf-8")
        headers = {} if payload is None else {"Content-Type": "application/json"}
        connection.request(method, path, payload, headers)
        response = connection.getresponse()
        data = response.read().decode("utf-8")
        check(response.status == status,
              f"{method} {path}: expected HTTP {status}, got {response.status} {data[:300]}")
        return json.loads(data) if data else None
    finally:
        connection.close()


class Journal:
    def __init__(self, timeout):
        self.timeout = timeout
        snapshot = request("GET", "/events")
        self.epoch = snapshot["epoch"]
        self.after = snapshot["latest"]
        check(self.epoch and snapshot["reset"] is True, "Initial /events must supply an epoch and reset")

    def command(self, method, path, body, operation, panel_id, expected_error=""):
        request_id = request(method, path, 202, body)["requestId"]
        expected = [str(request_id), operation, panel_id, expected_error]
        observed = []
        deadline = time.monotonic() + self.timeout
        while time.monotonic() < deadline:
            query = urlencode({"epoch": self.epoch, "after": self.after})
            page = request("GET", "/events?" + query)
            check(page["epoch"] == self.epoch and not page["reset"],
                  "Event journal reset during the test. Check whether ES restarted or the cursor expired.")
            for event in page["events"]:
                check(self.after < event["sequence"] <= page["latest"], "Event sequence out of order")
                self.after = event["sequence"]
                observed.append(event)
            self.after = page["latest"]
            for event in observed:
                if event["event"] == "command-result" and event["args"][:1] == expected[:1]:
                    check(event["args"] == expected,
                          f"Expected command-result {expected!r}, received {event['args']!r}")
                    return observed
            time.sleep(0.05)
        raise SmokeFailure(f"Timed out waiting for command-result {expected!r}")


def panel_event(events, name, args):
    matches = [event for event in events if event["event"] == name and event["args"] == args]
    check(len(matches) == 1, f"Expected one {name} {args!r}, found {len(matches)}")
    return matches[0]


def run(timeout):
    caps = request("GET", "/caps")
    check(caps.get("Events", 0) >= 2 and caps.get("NativePanels", 0) >= 3
          and all(caps.get(key) is True for key in ("DockedPanel", "DynamicComponentTree", "InputActionMap")),
          "Expected Events >= 2, NativePanels >= 3 and all three side-panel capabilities in /caps")
    journal = Journal(timeout)
    definition = json.loads(Path(__file__).with_name("scoreboard.json").read_text(encoding="utf-8"))
    panel_id = definition["id"] + "." + uuid.uuid4().hex
    definition["id"] = panel_id
    active = None

    def open_panel():
        events = journal.command("POST", "/panel", definition, "panel.open", panel_id)
        return str(panel_event(events, "panel-opened", [panel_id])["sequence"])

    def path(instance):
        return f"/panel/{panel_id}?instance={instance}"

    def close_panel(instance):
        events = journal.command("DELETE", path(instance), None, "panel.close", panel_id)
        panel_event(events, "panel-closed", [panel_id, instance, "closed"])

    try:
        active = open_panel()
        # Change the order and data while preserving the selected row's ID.
        view = copy.deepcopy(definition["view"])
        scores = view["children"][0]["children"][0]["children"]
        scores[1]["cells"][1] = "5400"
        scores.reverse()
        patch = {"view": view, "actions": definition["actions"]}
        events = journal.command("PATCH", path(active), patch, "panel.patch", panel_id)
        panel_event(events, "panel-updated", [panel_id, view["id"], active])
        invalid = {"view": {"id": "duplicate", "type": "list", "children": [
            {"id": "duplicate", "type": "row"}
        ]}}
        request("PATCH", path(active), 400, invalid)
        events = journal.command("PATCH", path(active), patch, "panel.patch", panel_id)
        panel_event(events, "panel-updated", [panel_id, view["id"], active])
        first = active
        close_panel(first)
        active = None

        # Reuse the panel ID, then send a command addressed to the closed instance.
        active = open_panel()
        check(active != first, "Reopening the same panel ID reused the old instance")
        events = journal.command("PATCH", path(first), patch, "panel.patch", panel_id, "panel-not-found")
        check(not any(e["event"] == "panel-updated" and e["args"][:1] == [panel_id] for e in events),
              "A rejected patch published a panel update")
        events = journal.command("PATCH", path(active), patch, "panel.patch", panel_id)
        panel_event(events, "panel-updated", [panel_id, view["id"], active])
        close_panel(active)
        active = None
    finally:
        if active is not None:
            try:
                close_panel(active)
            except (SmokeFailure, OSError, http.client.HTTPException, ValueError, KeyError) as error:
                print(f"Cleanup: {error}", file=sys.stderr)
    print("PASS: capabilities, event cursor, dock open, view replacement, invalid snapshot,"
          " stale instance rejection and close events")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--timeout", type=int, default=8, help="seconds to wait for each command (default: 8)")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    try:
        run(args.timeout)
    except (SmokeFailure, OSError, http.client.HTTPException, ValueError, KeyError) as error:
        sys.exit(f"FAIL: {error}")
