# Omonkey interface

An **Operate** surface inside Omarchy's visual system. Omarchy is the authority
for colors, typography, controls, borders, corners, focus, spacing and motion.
The supplied reference images guide hierarchy and navigation, not a fixed skin.

## Three views, one native popup

- **Playback:** live status and enable switch, a two-column grid of up to four
  favorites, current sound with library access, preview and silence/enable,
  volume, and navigation to Sound packs and Sound settings.
- **Sound packs:** name search, All/Favorites filters, real pack count, bounded
  scrolling rows with preview, favorite, use and imported-pack management.
  Import and Mechvibes browsing remain available. Imported-pack editing replaces
  the list until dismissed; removal is confirmed inline and protects playback.
- **Sound settings:** physical-keyboard selection, actual audio connection state,
  pack release-sound capability, a persisted native key-release switch, and
  accurate privacy guidance. Disable the switch for unsupported packs without
  clearing the user's preference.

## Native behavior and safety

- Use `qs.Ui` controls and `qs.Commons` tokens. Do not patch private child
  properties to force a dropdown palette. Selection uses native state or a
  restrained theme-accent tint, never screenshot-specific colors.
- `OmonkeyButton` adds role, readable name and an enabled-guarded accessible
  press action while preserving native interaction behavior.
- Button hierarchy is explicit: `primary` uses the live theme accent, contrasting
  ink and larger vertical padding; `secondary` uses a neutral tint and border;
  `quiet` has no resting fill/border. Primary surfaces retain their color and
  brighten by 12% on hover, never switching to a transparent native fill.
  Keep native borders, focus indication and press motion; other levels retain
  native fills.
- Destructive intent is independent of importance and uses the theme's urgent
  color. Removal stays quiet until confirmation; confirmation is the only
  prominent destructive action and Save becomes secondary during that step.
- Preview leads playback; Import leads the library; Save leads editing.
  Navigation, preview/favorite/edit icons and external links stay subordinate.
  The currently selected pack uses an Active status label, not a disabled button.
- Keep the authored keyboard mark. Action glyphs use Omarchy's Nerd Font set,
  with translated tooltips and accessible names.
- `OmonkeyText` always uses `Text.PlainText`. Escape dynamic labels passed to
  shell-owned controls that may use automatic rich-text detection.
- Status polling runs only while open and pauses while typing or dragging
  volume. Status-only updates must not reset library scrolling or search.
- Escape dismisses editing, returns to playback, then closes the panel.
  Pack-row keyboard focus scrolls that row into view; the outer popup also
  reveals focused controls when the available height is short.
- Search has a clear action; All/Favorites use the native selected state.
  Connection loss must not present cached audio readiness as current status.
- Do not invent latency, device names, switch weights, switch categories,
  audio controls, or shortcut badges from illustrative references.
- Source UI text is English with matching English/Spanish catalogs and live
  Omarchy translation fallback. Diagnostic errors remain English.

## Verification

`python3 tests/panel.py` renders playback, library, settings, editing, removal
confirmation, empty favorites, no results and offline states in an isolated
shell without contacting the active daemon.
Current renders were inspected on Omarchy 4.6.1 / Qt 6.12.1.
