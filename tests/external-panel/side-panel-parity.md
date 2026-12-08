# Interactive side panel compatibility audit

This source audit compares EmulationStation's [external panel at the review baseline][es] with [APIExpose's existing game-menu panels][source]. The examples below identify what a generic frontend would have to display and what the controller would have to do. The external application owns its data, rules, available actions and localized text. The startup splash is outside this audit.

## Frontend baseline

| Capability | What the reviewed implementation exposes |
| --- | --- |
| Native controls | A flat menu of text, local images, progress, actions, switches and option lists. Accept activates an action. Controls emit changes with component and instance IDs. |
| Updates | A patch changes the label or value of an existing component, or enables/disables an action. The initial component list and option sets are fixed for that instance. |
| Placement and input | A centered dialog or fullscreen menu on the GUI stack. The top panel receives input and Back closes it. An external panel can open a child while it owns focus. |
| Bounds | A definition accepts up to 48 components and an option list up to 32 choices. Up to four external panels can be open. The panel lease is 5–300 seconds, with a 120-second default. |

These controls cover individual fields and choices. A docked panel sharing the game menu, a tab strip, a selectable multi-column list, a player grid, structural updates and contextual controller bindings are gaps at this baseline. A stack of dialogs can exercise Back and close events, but does not demonstrate side-by-side input routing.

## Views and controller behavior to exercise

The following cases describe consumer behavior. The native checks and the remaining integration work are listed separately below.

| View or interaction | Reproduction and expected result |
| --- | --- |
| Game menu and panel focus | Open the game menu and show the panel alongside it. Left enters the panel. Right from its last tab returns input to the same game menu. Left at the opposite edge stops. Exercise Back separately in each feature. [Focus tests][focus] |
| Ranking tabs | Show My Records and, when known, the venue. Add This Cabinet when it has distinct rows. Insert rule tabs with results before World, up to eight additional rules. Add Live & Contest after World when an event appears. Preserve the active view when another tab appears. If the active live tab disappears, fall back to World. City and Country exist in the model but are disabled in the service. [Ranking tests][rules], [service switch][places] |
| Scores, personal history and replay | Move through a long list by row and in bounded pages of five. Show podium/rank changes where appropriate and personal history without a podium. Select rows with and without a replay and verify the action prompt follows the selection. [Score model][score], [row actions][replay] |
| Live events and contests | Change the selection between events with different actions. Exercise Join and Watch where offered. Remove the selected event during a refresh and check the next action still addresses a visible event. [Event rows][content] |
| Training and speedrun catalogues | Navigate grouped rows with headers, attempt markers, aligned values and a details pane. Up/Down selects an entry, LB/RB jumps between groups. Switch tabs and return to the saved cursor. Shorten the list while the last row is selected. [Catalogue tests][catalogue] |
| Challenges | Browse a vertical sequence of illustrated banners. Left/Right changes tabs even on a banner. Headers stay outside the selectable entries. Verify both short and wrapped descriptions in the detail pane. [Catalogue tests][catalogue], [challenge content][challenges] |
| Records | X selects a record type, LB/RB selects an event within that type. Scroll until the player's record is pinned, then scroll back. This view has no launch action. Check the empty catalogue when no times exist. [Record tests][records], [navigation tests][catalogue] |
| Multiplayer lobby and invitations | Display two seats in columns, three or four in a 2×2 grid and other capacities as rows. An invite list uses rows. Update readiness, empty seats and the countdown while the user chooses a character. For APIExpose 1.9.243, a single Back (short or long) closes the panel and requests departure; held R and the waiting-room selection overlay are removed. A protected countdown or launch is not cancelled. A waiting panel stays open while idle; keep its native lease renewed. [Seat layout][seats], [updated input tests][multi243], [exit policy][exit243] |
| Adventures and heroes | Show Invite, the room name or New Adventure, and My Adventures. Add Heroes only for compatible games. On an invitation, A joins and X declines. On a saved adventure, A opens and X duplicates. Held A starts from the room tab. Select a hero held elsewhere and check that its unavailable state is visible. [Adventure tests][adventure], [hero tests][heroes] |
| Mass Run | When the selected game offers an open room, add the room tab with status and counters. Switch away while room data changes, then return and verify the displayed state and Join action. [Challenge content][challenges], [room implementation][mass] |
| Nested ghost settings | On an eligible speedrun or training entry, X opens a selector over the detail view. Choose personal, world, both or none. With none selected, opacity and names become inactive and navigation skips them. Close with A or B and return to the same entry. Y launches an eligible event only with the selector closed. [Input routing][ghosts], [selector tests][ghosttests] |

## Results on the revised frontend

The native ES build was exercised on Linux using X11/Xvfb, a selected test game and keyboard input mapped through ES. Two tests passed:

- [HTTP smoke test](smoke.py) opened the [two-tab fixture](scoreboard.json) with a table and a two-seat grid. It reordered the rows in a snapshot, confirmed the same panel instance, rejected duplicate IDs and verified that an obsolete instance could not mutate a reopened panel. Both panels emitted matching close events.
- [Optional X11 keyboard test](keyboard_x11.py) opened the native game menu with held confirm, rejected a stale menu instance, attached a left dock and transferred focus in both directions. A scoped X action and distinct short/held Y actions reached the selected row, including a held action across a snapshot reorder. Back returned from a detail to its row, then closing the host also closed the matching dock.

Additional Linux checks on the same executable verified the right-hand dock in both directions, removal of the retained menu context on close, and the six original flat control types with component patches and keepalive. Starting ES with the setting omitted kept the three new capabilities out of `/caps` and returned HTTP 404 for `/events` and `POST /panel`.

The standalone [view/input tests](../external_panel_view.cpp), [navigation tests](../external_panel_navigation.cpp) and [event journal tests](../external_frontend_event_journal.cpp) also passed under UndefinedBehaviorSanitizer. They exercise group and five-row paging, pinned rows, disabled entries, short/held Back, and focus restoration when the selected record moves. A consumer can supply medal images or rank markers on rows. The visual treatment of the podium still needs review with the target theme.

The [Windows x64 validation build](https://github.com/Nelfe80/emulationstation/actions/runs/47636716807) compiled source `e1e952a` in Release mode with MSVC and `RETROBAT=ON`, verified the AMD64 executable header, and ran `emulationstation.exe --help` successfully. The interactive results above were recorded on Linux/X11.

Remaining acceptance work uses APIExpose data on a RetroBat/Windows cabinet. It includes rule and live tab changes, group jumps and pinned records, actual multiplayer room transitions, invitation and hero actions, ghost settings and disabled fields. Verify labels and visual layout with the cabinet theme and physical controller. The live tests used fixture data and recorded events.

### Direct navigation after an invitation

The [navigation fixture](navigation_smoke.py) selected two identically named ROMs by their source systems and paths, opened Favorites and custom collections (bundled and standalone), and showed the carousel or a system’s list without a game. Two physical systems under one tile opened distinct lists when their folders were visible. Keyboard acceptance from an invitation selected the target, opened its native game menu and dock, then produced the confirmed result. Acceptance from that dock could return to a carousel with a panel. A hidden ROM, a nonmember and a stale source instance kept the invitation available. Keyboard input during navigation interrupted the pending destination panel. These interactions were exercised in Linux/X11 with fixture data. The fork also kept the navigation capability absent and returned HTTP 404 for the new route with the integration disabled. In that same configuration, the existing system catalogue, game-list endpoint and mapped navigation input continued to return HTTP 200. The [Windows x64 build for navigation](https://github.com/Nelfe80/emulationstation/actions/runs/47638959161) targets source `7ed134b`.

The [APIExpose compatibility contract](contrat-apiexpose.md) defines how a future consumer can keep its existing Windows panels and navigation when these capabilities are unavailable.

### Before and after a game

The [presentation contract](presentation.md) covers passive overlays, full-screen scenes and data embedded in a theme. On Linux/X11 the [scene test](presentation_smoke.py) checked that the game list still accepted input under a badge, that Back dismissed the pre-game scene, and that choosing Play waited for the client's explicit launch command. The configured test program recorded the selected ROM and system once per launch, including one rematch from the matching result scene. The [theme test](theme_data_smoke.py) checked rendered text and visibility across changes of selection. The [RetroBat launcher study](lancement-retrobat.md) identifies the additional work for per-session core and netplay choices, replay and capture.

### APIExpose 1.9.243 delta

The five published commits change the consumer's room lifecycle, wait-for-invite logic and emulatorLauncher arguments, not ES capability negotiation or generic view schemas. The updated [integration contract](contrat-apiexpose.md) assigns room membership, exit guards and arrival confirmation to APIExpose. Existing split press/hold bindings remain valid for other panels. For a single Back binding, [external_panel_back.cpp](../external_panel_back.cpp) checks one logical action after inactivity, including repeat/hold/release and an unbound shoulder. [room_wait_smoke.py](room_wait_smoke.py) exercises a native dock with 50 seconds of inactivity and lease renewals, then checks controller input and one native close without changing the game selection. These are frontend-only tests; the consumer and real netplay still need their own acceptance run.

## Native acceptance run

1. Use a controller with known ES mappings. Record the ES revision, consumer revision, theme, resolution and test data. Start in a game list with a specific game selected.
2. Enter the game menu, move focus to the panel and back, then open another native menu. Record which surface handles each input and whether the game selection survives. Repeat with the opening button still held.
3. Use the tab → list → entry → details hierarchy, with duplicate display labels and distinct IDs. Add, remove and reorder rows and tabs during navigation. Verify the active identity, bounded fallback, detail pane, pinned row, scroll and help bar after each refresh.
4. Exercise empty, loading, populated, cached/offline and failed states. Refresh after selecting another game and after reopening a panel with the same ID. A late update must leave the new selection and instance intact.
5. Open a nested selector, vary dependent settings, then cancel. Compare the selected row and tab before and after. Repeat with remapped confirm/back controls and collect action/change events to detect duplicate activation.
6. Record each result with the input sequence, expected and observed state, and event trace or screenshot. Mark cases that the build cannot express as gaps. Run input and focus cases in a live ES session.

[es]: https://github.com/Nelfe80/emulationstation/blob/e5a1e63f0144a83e7b925815f698d956ad557967/es-app/src/guis/GuiExternalPanel.cpp
[source]: https://github.com/Nelfe80/RetroBat-APIExpose/tree/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api
[focus]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/LeaderboardPanelModelTests.cs#L91-L143
[score]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Leaderboard/LeaderboardPanelModel.cs#L300-L368
[replay]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Leaderboard/LeaderboardInputService.cs#L2573-L2581
[rules]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/LeaderboardRulesTabsTests.cs
[places]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Leaderboard/LeaderboardInputService.cs#L129-L133
[content]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Leaderboard/LeaderboardOverlayService.cs#L158-L215
[catalogue]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/DefisPanelModelTests.cs
[challenges]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Leaderboard/LeaderboardOverlayService.Defis.cs#L14-L91
[records]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/DefisRecordsTests.cs#L139-L199
[seats]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Multiplayer/MultiplayerPanelService.cs#L2753-L2758
[multi]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/MultiplayerPanelModelTests.cs
[adventure]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/AdventureListeTests.cs#L227-L286
[heroes]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/HavreTests.cs#L42-L148
[mass]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Speedrun/DefisPanelService.MassRun.cs
[ghosts]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/src/RetroBat.Api/Speedrun/DefisPanelService.cs#L417-L565
[ghosttests]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/76372edacd6f01f18fe73c569a7d8e271055e622/tests/RetroBat.Api.Tests/FantomesAffichageTests.cs

[multi243]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/6906893be898ffd395a5fc96554132550eced54f/tests/RetroBat.Api.Tests/MultiplayerPanelModelTests.cs
[exit243]: https://github.com/Nelfe80/RetroBat-APIExpose/blob/6906893be898ffd395a5fc96554132550eced54f/src/RetroBat.Api/Multiplayer/MultiplayerPanelService.cs
