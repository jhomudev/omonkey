# Native UI iteration 1

User-approved scope: reorganize existing controls into playback, library and
settings; add persistent favorites and name search. Keep development on
`develop`, keep releases paused, and deploy a tested iteration for user feedback.

## Direction contract

**THESIS:** Make daily sound switching immediate while keeping pack management
and device settings out of the playback path.

**OWN-WORLD:** Omarchy's native component language, live theme, font, spacing,
focus and motion take precedence over the supplied reference screenshots.

**STORY:** Star sounds in the searchable library, select favorites from playback,
and manage imported packs or keyboard capture without losing current settings.

**FIRST VIEWPORT:** Compact native header and switch, two-column favorites,
current sound, preview/silence, volume, and two navigation actions. No fictional
latency badge, switch specifications or audio controls.

**FORM:** User-pinned three-view structure; no random concept selection.
The existing `KeyboardPanel` remains the container. Each view has a focused QML
component; library rows scroll within a bounded viewport.

**FINISH:** unreviewed and undocumented is unfinished; this build ends with the
finish review, the verdict, DESIGN.md, and every shipping raster carrying its provenance.

## Iteration boundary

Favorites persist up to 32 IDs with rollback on failed saves. Search is local,
case-insensitive and does not change playback. Import, preview, rename/remove,
volume, stable keyboard filtering and lock-screen safety remain available.
No output selection, buffer tuning, pitch variation or release-sound toggle is
introduced. No raster assets ship; the screenshots are references only.

## Finish review

Verdict: ready for the user's first live UI test. Omarchy controls and live tokens
are preserved; the references' three-view hierarchy is implemented without
invented audio settings or measurements. Existing controls remain reachable.
Names render as plain text, including markup-shaped input.

- `./bin/test`: 40 Qt tests and 27 model assertions passed, plus CLI/import tests.
- `python3 tests/panel.py`: five views rendered with no plugin QML errors; search,
  favorites filtering and status-only snapshot stability passed. Renders with
  four favorites and 11 library packs were inspected.
- All five QML files lint with 25 classified upstream/dynamic-content warnings,
  no new warning categories; mechanical design detection returned no findings.
- Offline bundle and prebuilt-installer smoke tests passed.
- Real pointer/keyboard interactions and RTL remain part of live user testing;
  reference-only audio controls and publishing remain out of scope.
