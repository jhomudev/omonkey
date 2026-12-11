# Panel.qml lint baseline and residual warnings

`tests/qml-warnings.py` guards the plugin-owned fixes below and counts the
remaining warnings exactly. Re-run it (it is part of `./bin/test`) after any
Omarchy or Qt upgrade; a changed count means the classification here must be
re-evaluated, not suppressed differently.

Evaluated on Omarchy 4.6.0-1 with Qt/qmllint 6.12.1 at release 0.1.1 code
(HEAD `b7f4a66`). Baseline: 122 warnings.

| Category | Baseline | After fix |
| --- | ---: | ---: |
| `unqualified` | 83 | 0 |
| `missing-property` | 35 | 35 |
| `block-scope-var-declaration` | 2 | 0 |
| `property-override` | 1 | 0 |
| `renamed-type` | 1 | 0 |

## Genuine plugin defects fixed in Panel.qml

- `property var state` shadowed the native `QQuickItem.state`. The daemon
  snapshot is now `daemonState`; every binding and assignment was updated
  (`sounding`, status parsing, volume optimistic update, and all content
  bindings). Qt docs and the Omarchy plugin guide both warn against naming a
  property after one every item already has.
- `ShellIpc` is renamed to `Commons.ShellIpc` in the installed `qmldir`;
  the declaration now uses the qualified name.
- Keyboard icon canvas loops used block-scope `var`; they now use `let`.
- The Repeater delegate already declared `required property var modelData`.
  It now also has `id: packRow`, and its children qualify access as
  `packRow.modelData.*`, as Qt requires for bound delegates.
- `pragma ComponentBehavior: Bound` was added. Under `Bound`, nested
  components bind to their defining file context, so outer IDs (`root`,
  `strings`, `control`, `panel`) stay valid inside the lazily loaded
  `KeyboardPanel` content, the bar icon `Component`, and the delegate,
  without depending on the creating object's private context. This does not
  forbid outer IDs; it makes their resolution deterministic. No name clashes
  between outer IDs and inner properties were found in this file.

## Current residual: 28 `missing-property` warnings (known static limits)

The three-view refactor shares plain-text/button components and lints all six shipping
QML files, rather than only Panel.qml. Re-evaluated on Omarchy 4.6.1 / Qt 6.12.1;
no other warning category is present. The historical table above describes the
original 0.1.1 fix.

These warnings are not suppressed and no repo-wide lint disable was added.

- 26 are upstream generic-object tokens: `Commons.Color.popups.text` (10),
  `Style.font.*` (1 `family`, 12 `caption`, 1 `body`, 1 `title`),
  and `Style.spacing.controlPaddingY` (1).
  At runtime they exist: `Color.qml` defines
  `popups` as a `QtObject` with `text`/`background`/`border`, and `Style.qml`
  defines `font` and `spacing` as `QtObject` token groups. qmllint types them
  as plain `QObject`, so member access looks missing.
- 2 are `panel.loadedContent.adjustingVolume` and `resetScroll()`. `KeyboardPanel.loadedContent`
  is typed `Item`; the plugin's lazily loaded content root declares
  an interaction guard combining volume dragging and library text focus; the timer reads
  it only behind `panel.loadedContent &&`. Built-in panels use the same
  `loadedContent.<member>` pattern, and the installed shell's `.qmllint.ini`
  disables these same categories for its own tree.

## Reproducible lint invocation

Pointing `-I` at the shell directory is wrong: `qs.*` is a virtual module
namespace, not a physical directory under that path, and produces 244
spurious warnings. Create an isolated import root instead:

```sh
LINT_ROOT=$(mktemp -d)
ln -s /usr/share/omarchy/shell "$LINT_ROOT/qs"   # $OMARCHY_PATH/shell on your system
/usr/lib/qt6/bin/qmllint -I "$LINT_ROOT" Panel.qml Playback.qml Library.qml Settings.qml OmonkeyText.qml OmonkeyButton.qml
```

qmllint exits 0 by default even with warnings, so judge the output, not the
exit code. Expected output: exactly the 28 `missing-property` warnings above.

## Runtime validation and its limits

- `TMPDIR=/tmp/opencode omarchy agent look plugin . --out preview.png`
  renders the bar widget (27x26) and reports no plugin QML errors. This only
  proves bar creation, including the icon `Component`.
- Lazy popup content was exercised in an isolated Quickshell harness (same
  agent-look pattern: floating, unfocused window, scratch config) that calls
  `KeyboardPanel.ensureContent()` without opening the panel. That builds the
  content tree and evaluates its bindings — including `daemonState`,
  `Model.available(...)`, and the slider value — without keyboard capture,
  without opening the real popup, and without running toggle/volume/preview
  commands. A separate plain-Qt replica (Loader in another file, `Bound`
  content, required-property delegate) verified outer-ID resolution and
  delegate `modelData` delivery under both behaviours.
- `python3 tests/panel.py` now provides a repeatable isolated render of the
  actual lazy content in playback, library, settings, editing, removal confirmation,
  empty-favorites, no-results, offline and primary-hover states.
  It replaces only the executable path in a temporary copy with `/usr/bin/true`,
  never opens the real popup or contacts the installed daemon, and saves captures
  under `/tmp/opencode/omonkey-panel/`. Run only in an unlocked Hyprland session.
  These renders were checked on Omarchy 4.6.1 / Qt 6.12.1 without plugin QML errors.
  The harness also checks name search, favorites filtering and snapshot stability
  during status-only changes, without mutating real user preferences.
  It also exercises accessible press/disabled behavior, clear-search, a short
  viewport's focus-reveal helper, and offline audio status with a stale ready snapshot.
- Not tested: pointer/keyboard interaction with the popup controls (toggle,
  slider keys/drag, preview/import/download buttons), RTL mirroring, and the
  delegate download click with real pack data. Rendering verifies construction
  and bindings, not real pointer/keyboard interaction.
