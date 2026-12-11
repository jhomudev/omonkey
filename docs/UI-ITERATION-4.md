# Iteration 4: visual action hierarchy

User request: buttons must communicate importance rather than look equivalent.
Preserve Omarchy's native design, functions and live theme.

## Roles

- **Primary:** theme accent fill, contrast-selected black/white text, larger
  vertical padding. Preview, Import, Save and offline Retry lead their contexts.
- **Secondary:** subtle neutral fill and border. Change, Use, silence/enable,
  library navigation and Cancel support the primary action.
- **Quiet:** no resting fill or border. Back, View all, Settings, icons and
  external browsing remain available without competing for attention.
- **Destructive:** theme urgent color, independent of importance. Remove is
  quiet; its explicit confirmation becomes primary while Save is downgraded.

The current pack is marked by an Active status label rather than an action-like
disabled button. No hardcoded accent/red, private component patching, new audio
features or new settings are introduced.

## Verification

The existing eight-state render harness checks primary/destructive contrast,
theme-derived colors, secondary/quiet differentiation, native hover palette,
disabled feedback and accessibility behavior. Source behaviors and persistence
remain covered by the existing suite. Live pointer/keyboard and alternate-theme
feedback remain the user's next validation after deployment.

Finish review: the eight current-theme captures were inspected. All hierarchy,
contrast and accessibility checks passed, along with 42 Qt tests, 33 model
assertions, CLI integration and the mechanical design scan. Lint has 28
classified static-limit warnings: three additional references to existing
upstream token groups, with no new warning category.

## Hover correction

User feedback found the inherited native hover fill replaced the primary accent
with a dark/transparent surface. Filled actions now own their color through a
conditional QML state: retain the semantic hue/alpha and apply `Qt.lighter(1.12)`
while hovered. Foreground contrast follows the resulting fill. Native border,
focus indication and press motion remain; leaving primary importance restores
the original native color binding.

Regression checks wait for the actual rendered hover color, verify restoration
to secondary styling, and capture a ninth `playback-hover` state. The harness
reports QML failures immediately rather than concealing them behind a timeout.

## Polling flicker correction

Read-only status requests no longer mark controls busy. A user command arriving
during a poll is queued until the process exits, preserving serialized commands
and real action/offline guards. Favorite delegates now depend on the stable
library snapshot rather than the complete daemon state, so unchanged favorites
are not recreated on every status update.

The isolated harness uses a delayed fake executable, checks enabled/opacity and
delegate identity during polling, and verifies that a queued selection actually
runs. It never invokes the installed daemon. This addresses Omonkey's polling
paths; it does not establish a cause for similar symptoms in other applications.
