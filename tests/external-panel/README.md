# Native external panels

A local application can ask EmulationStation to render a panel, update its contents and report controller actions. Set the ES setting `ExternalFrontendApi` to `true` and enable the HTTP server. On a running instance, query `GET http://127.0.0.1:1234/caps` and check for a supported panel version (currently `NativePanels: 3`), `Events: 2` and the features your client needs. Structured docked panels use `DockedPanel`, `DynamicComponentTree` and `InputActionMap`. The experimental API defaults to disabled. The client owns the data, translations and actions.

The fork also advertises three independent capabilities. `PresentationOverlay: 1` draws passive notifications over the frontend. `PresentationScene: 1` supports a fullscreen pre-game or results composition with controller choices. An explicit command on the displayed scene can send the selected game through the configured ES launch path. `ThemeDataBindings: 1` feeds text and visibility in a theme that declares matching keys. The ES startup splash is outside this integration. [Presentation protocol and examples (French)](presentation.md) · [RetroBat launcher behavior and compatibility (French)](lancement-retrobat.md)

### Optional presentation of rows and cards

A client that sees the boolean `PanelRichRows: true` in `/caps` may set a node’s optional `visual` object. Keep the ordinary label, cells, stable ID and action map. Omit `visual` when the capability is absent. ES uses the current menu theme for fonts and selection, and uses this metadata exclusively for drawing.

| `visual.kind` | Node and content |
| --- | --- |
| `ranked` | A row. `section` inserts a section heading when it changes, `prefix` labels the rank and `value` aligns the score. `icon: "trophy"`, `trend` (−1, 0 or +1), `verified`, `pending` and `caption` decorate the row independently. Optional `fields` pairs draw compact marks before the value. `accent` supplies an optional semantic value color. |
| `identity` | A row or card. `monogram` and optional six-digit RGB `accent` identify a player when no portrait is available. `prefix`, `section` and `caption` describe the seat and player. `signal` draws zero to four bars. `value` displays the supplied latency string when present. |
| `session` | A list or grid. Its existing container label is the session header above the main tabs. |
| `options` | A list with up to eight distinct `[key,label]` pairs. `value` identifies the current key. The row of choices is drawn above the records, and existing actions remain responsible for switching. |
| `anchor` | A trailing row or card that holds focus before a selection. An identity layout keeps its real seat count when this anchor is present. |
| `metrics` | A row with exactly two `fields` label/value pairs. The `indicator` flag draws a status marker, and `value` displays the explanatory rule below the cards. |
| `banner` | A row with its label, optional image and secondary text. |
| `picker` | A list drawn over up to eight read-only `fields` pairs of context. Its selectable children and all input bindings use normal list navigation. |

Text is plain UTF-8. The maximum sizes in bytes are 160 for `prefix` and `section`, 512 for `value`, `caption` and each member of a `fields` pair, and 32 for `monogram`. IDs, patch ownership, focus and action delivery follow the existing panel protocol.

## Open a panel

[scoreboard.json](scoreboard.json) opens a two-tab panel on the left. With ES in the foreground and the system or game list settled, run:

```sh
curl -sS -H 'Content-Type: application/json' --data-binary @tests/external-panel/scoreboard.json http://127.0.0.1:1234/panel
```

Read the initial `GET /events` before sending the command. Save its `epoch` and `latest`, then poll `GET /events?epoch=<epoch>&after=<latest>`. HTTP 202 acknowledges a queued command. Its final result is `command-result [requestId, operation, id, error]`; an empty error means success. The sequence of `panel-opened [id]` identifies the panel instance. Keep that number for patches, keepalives and closing the panel. Resynchronise from the returned state if the journal reports `reset`.

| Opening field | Meaning |
| --- | --- |
| `id`, `title` | Required. Panel and node IDs use letters, digits, underscores, periods or hyphens, up to 80 characters. Display labels can change independently of IDs. |
| `view` or `components` | Send exactly one. Existing flat panels can use text, images, progress bars, actions, switches and options. A view contains the structured navigation tree described below. |
| `dock`, `widthPercent` | Optional. Dock on the left or right at 25–75% of the display width (42% by default). Omit the dock for a centered panel. `fullscreen: true` selects the fullscreen presentation and excludes a dock. |
| `selectionSequence` | Optional nonzero sequence from the active frontend selection. ES rejects an open against a different selection. |
| `gameMenuInstance` | Optional nonzero sequence of `game-options-opened`, valid for a dock. ES rejects a delayed open after that particular menu closes or is replaced. |
| `leaseSeconds` | 5–300 seconds, default 120. An accepted patch renews the lease. Use a keepalive when the data is idle. |
| `focusId`, `actions` | Optional in a view. Supply a stable focus target and controller bindings. |

### Attach to the native game menu

When the player opens a game's options, ES publishes `game-options-opened [system, path, selectionSequence]`. The last argument is zero if a matching selection has not settled. A client connecting late can read the open event from `state.gameMenu`, which is null when the menu has closed. Use the event's own sequence as `gameMenuInstance`, and include the nonzero selection sequence when available. This lets the client fetch data asynchronously without attaching it to another game.

The menu initially retains controller input. Press toward the dock to enter it. At the outer edge of its root view, press toward the menu to return. Nested views consume Back before the root. `game-options-focus [menuInstance, menu|panel]` reports ownership. Closing the host menu also closes its dock. When the dock is opened directly from the game list, it takes focus immediately.

## Navigate to a view before opening a panel

The proposed [APIExpose compatibility contract (French)](contrat-apiexpose.md) describes capability negotiation, existing-frontend behavior and recovery after an interrupted invitation.

A local client can send one `POST /navigate` request after accepting an invitation. Check that `GET /caps` advertises `FrontendNavigation: 1`. Send a UTF-8 JSON body of up to 64 KiB. ES selects the view through its own system and game lists. The client does not need the theme's navigation axis or the distance from the current cursor.

| Destination | Request body |
| --- | --- |
| Select a system in the carousel | `{"system":"megadrive"}` (equivalent to `"view":"system"`) |
| Open that system's game list | `{"system":"megadrive","view":"gamelist"}` |
| Select a game in its home system | `{"system":"megadrive","path":"./Example.bin"}` |
| Select the same game inside Favorites | `{"system":"megadrive","collection":"favorites","path":"./Example.bin"}` |

Use ES internal system and collection names. With a game, `system` identifies its source system even when the requested list is a collection. Use its exact ROM path as reported by ES, or a path relative to the system’s ROM directory. An item missing from the requested collection produces an error. The carousel form requires the system’s own visible tile. The game-list form opens the system’s root, or its visible folder inside a grouped system. Without a path, ES chooses the highlighted entry.

For example, this request takes a player to a game in a collection, then shows its invitation panel. The application supplies the actual room details, ROM path and collection name.

```json
{
  "system": "megadrive",
  "collection": "favorites",
  "path": "./Example.bin",
  "panel": {
    "id": "room.42",
    "title": "Multiplayer room",
    "dock": "left",
    "view": {
      "id": "players",
      "type": "list",
      "children": [{"id": "host", "type": "row", "label": "Host", "cells": ["Ready"]}]
    }
  }
}
```

If the player accepted inside an existing native panel, include `"fromPanel":{"id":"invitations","instance":123}` using the sequence of that panel's own `panel-opened` event. ES checks the active source and the destination before dismissing that panel. A different open dialog retains control. For a dock attached to the target game's native options menu, include `"openGameMenu":true` with a game and a docked panel. By default the panel opens on the displayed game list. Omit `panel` for navigation alone. The destination panel’s `selectionSequence` and `gameMenuInstance` are assigned by ES.

Subscribe to `/events` with its current epoch and cursor before posting. After HTTP 202, match the returned `requestId` to `command-result [requestId, "navigate", target, error]`, where `target` is the supplied path or, for a system-only request, the system name. Success comes after the intended view has settled and been drawn and any requested panel has opened. `navigation-completed` supplies the actual selection (view, displayed system, collection, source system and path) followed by its sequence. This confirmation also works when the target was already selected. The panel retains its own instance ID for later updates or closing. The command selects the game without launching it.

| Result | Meaning for the caller |
| --- | --- |
| HTTP 400 | Check the JSON fields. A collection requires a game path. A native options menu requires a game and a docked panel. |
| `system-not-found`, `system-not-visible`, `collection-not-found` | The requested system, carousel entry or collection is unavailable in this frontend. |
| `game-not-found`, `game-not-in-collection`, `game-not-visible` | Check the source system, exact ROM path, collection membership and active filters. |
| `source-panel-changed`, `frontend-not-ready` | The invitation instance is stale, or the frontend cannot currently navigate. Keep the player's current UI in control. |
| `navigation-busy`, `navigation-interrupted`, `navigation-timeout` | Another command is in progress, the user or frontend changed context, or the requested selection failed to settle. Recheck the current state before issuing another command. |

When wiring APIExpose, `GotoSystemAsync` can use the carousel form and `GotoGameAsync` can use the exact game form. In the invitation handler, send the accepted room's destination and panel together. If acceptance came from a native ES panel action, carry the originating panel’s ID and instance into `fromPanel`. Treat the matching successful `command-result` as the end of the operation. The [navigation smoke test](navigation_smoke.py) exercises this sequence on a disposable catalogue.

## Describe the view

| Type | Children and presentation |
| --- | --- |
| `tabs` | Direct `tab` children. Each tab has a label and one child view. Add, remove and reorder tabs in a replacement snapshot. |
| `list` | Direct `row` or `group` children. A group contains rows and renders a non-selectable heading. `label` is the leading column, and `cells` supplies up to eight additional column headings or row values. |
| `grid`, `carousel` | `card` children. Grid `columns` accepts 1–12 (default 3). Cards and rows support labels, local images, cells and an optional child view. Disabled entries remain visible. |
| `detail` | `field` children with a label and text cells. Accept enters the selected row or card's child view; Back restores the parent selection. |

For a list, set `paging` to `rows` to move five selectable rows with the shoulder buttons, or to `groups` to jump to the next or previous nonempty group. With the field omitted, the shoulder buttons change tabs. An explicit binding takes precedence.

Rows and cards may include a `description` shown alongside the current content. Set `pinned: true` on one row of a list to keep the player’s record visible while other rows scroll. A group heading does not count as a separate list.

Use unique node IDs throughout a snapshot, including group and tab IDs. Labels can be identical. A snapshot supports up to 512 nodes, 12 levels and a 64 KiB request. Images must meet the existing local-file checks. Short lists, empty tabs and an empty catalogue are valid states. Choose stable IDs from the consumer's data, so a sorting change, translation or refresh retains the right selection.

## Bind controller actions

Each binding has an `id`, `button`, `gesture` (`press` or `hold`) and a localized `label`. Optional `scope` selects a node and its descendants. The most specific binding for a button and gesture wins. Bind `accept` and `back` using the user's ES mapping. Other names include `x`, `y`, `start`, `select`, `pageup`, `pagedown`, `l2`, `r2`, `l3` and `r3`.

```json
[
  {"id":"watch","scope":"scores","button":"y","gesture":"press","label":"Watch replay"},
  {"id":"ready","scope":"seats","button":"back","gesture":"press","label":"Cancel"},
  {"id":"leave","scope":"seats","button":"back","gesture":"hold","holdMs":800,"label":"Leave room"}
]
```

The four directions (`up`, `down`, `left`, `right`) can also be bound within an explicit scope. For example, bind Left/Right on an opacity setting and leave ordinary list navigation available elsewhere.

Where press and hold share a button, releasing before the threshold selects the short action. A hold fires once and consumes that release. The default threshold is 600 ms and the supported range is 200–3000 ms. ES emits `panel-input [panelId, focusedNodeId, actionId, gesture, instance]`. Ordinary row activation emits `panel-action [panelId, rowId, instance]` and local navigation can emit `panel-focus [panelId, nodeId, instance]`. The binding's ID and the focused object's ID travel separately so the client can resolve a contextual action after a list reorder.

## Update and close

Send `PATCH /panel/<id>?instance=<n>` with a complete `{"view": ..., "actions": [...]}` snapshot. The tree and bindings change together on the UI thread. Omit `focusId` to retain surviving selections by ID. Include the complete action list on refresh; omitting it clears bindings. Use the same instance for the independent `{"keepalive":true}` patch. Legacy flat panels retain their component patch format. Use `DELETE /panel/<id>?instance=<n>` to close. A previously closed instance cannot modify a newly opened panel with the same ID.

For the single-Back regression, compile and run [external_panel_back.cpp](../external_panel_back.cpp) with the same compiler and headers as the other standalone panel tests. For the 50-second wait and lease regression on a dedicated X11 fixture, run `python3 tests/external-panel/room_wait_smoke.py` after configuring keyboard mappings and disabling the screensaver/sleep for the fixture. The tests do not contact a multiplayer service.

For a working client and the negative cases, run `python3 tests/external-panel/smoke.py` with a focused ES game list. The [compatibility audit and controller scenarios](side-panel-parity.md) describe the consumer behaviors used to evaluate this interface.

## Upstream safety regressions

`GET /quit?confirm=menu` retains its HTTP response and authorization; opening the confirmation menu is dispatched to the UI thread. On a disposable foreground ES instance, request this route, cancel with Back (do not confirm exit), then verify the selection, navigation and external panel behavior. The source guard checks the dispatch boundary; this manual scenario is a separate runtime check.

Malformed additional `es_systems_*.cfg` files or files lacking `systemList` no longer abort loading other additional files. The navigation smoke fixture includes both invalid cases and valid additional systems; the normal system, collection and game navigation assertions exercise that catalogue. Main `es_systems.cfg` validation is unchanged.
