# Native external panels

A local application can ask EmulationStation to render a panel, update its contents and report controller actions. Set the ES setting `ExternalFrontendApi` to `true` and enable the HTTP server. On a running instance, query `GET http://127.0.0.1:1234/caps` and check for `NativePanels >= 3`, `DockedPanel`, `DynamicComponentTree` and `InputActionMap`. The experimental API defaults to disabled. The client owns the data, translations and actions. This interface does not start emulators or implement a startup splash.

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

For a working client and the negative cases, run `python3 tests/external-panel/smoke.py` with a focused ES game list. The [compatibility audit and controller scenarios](side-panel-parity.md) describe the consumer behaviors used to evaluate this interface.
