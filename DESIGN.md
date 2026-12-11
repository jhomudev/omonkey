# Omonkey interface

An **Operate** surface inside Omarchy's established visual system, not an
independent application identity.

- Use `qs.Ui.Panel`, `KeyboardPanel`, `BarIconButton`, `ToggleSwitch`,
  `Dropdown`, `PanelSlider`, and `Button`; inherit colors, type, spacing, borders, corners,
  mirroring, and animations from `qs.Commons`.
- One column at 400 scaled pixels: keyboard mark, title/status and switch;
  installed-sound picker and accented preview; Omonkey-only volume slider;
  import/download actions, error/retry when needed, privacy note.
- A native keyboard picker filters capture. Imported-pack management replaces
  playback controls in the same panel rather than making the popup taller:
  library selector, preview, name field, save, and inline remove confirmation.
- The name field retains drafts across status refreshes; the status timer pauses
  while typing. Removal requires a second explicit action, offers Cancel, and
  stays disabled for the current playback pack.
- Reuse the bar's keyboard mark in a softly tinted header tile. A status dot
  accompanies readable status text; accent means connected, enabled, ready,
  and not paused. Shared separators distinguish playback from library actions.
- The bar uses an authored keyboard pictogram, accent-colored when enabled.
- Control focus is keyboard-visible; Escape closes the popup. No decorative
  animation or independent theme files.
- The sound picker's trigger uses solid theme accent with contrast-selected
  black/white text; its options keep the native popup palette. A square
  ghost button uses the accent-colored Tabler `stack-plus` icon without a resting
  fill or border, matches the selector's height, and exposes "Find sounds on
  Mechvibes" as tooltip and accessible name. Native hover and focus states remain.
- Dynamic text is plain text. Escape data before passing it to shell-owned
  controls that may use automatic rich-text detection.
- English source strings, English and Spanish catalogs, live Omarchy language
  fallback. Diagnostic errors remain in English.

Verified by rendering the plugin in Omarchy 4.5.0-3 at 1920×1080.
`docs/omonkey.png` is a cropped screenshot of the real plugin, with no
surrounding desktop content. It is not generated artwork or a mockup.
