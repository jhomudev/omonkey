# Native UI iteration 2

Scope: harden the existing three views after the user's successful live test.
Keep Omarchy's native design and current functions; add no new audio features.

- Reveal keyboard-focused controls in a short outer popup, in addition to the
  pack list's existing row scrolling. Clamp scroll positions to content bounds.
- Add a clear-search action and native selected-state feedback to filters.
- Add accessible button role/name/press behavior through `OmonkeyButton`, which
  inherits the native component and does not alter its visuals. Disabled actions
  must not activate through accessibility.
- Report audio status as unavailable when disconnected, even if cached state
  says ready. Preserve preferences and favorites across the active update.

## Verification

The isolated renderer covers eight states, clear-search, accessible actions,
disabled activation, short-viewport reveal and stale offline readiness.
Model tests cover scroll clamping and oversized focus targets.
All six QML files are linted; bundle tests require the new button component.

Finish review: eight captures were inspected without plugin QML errors or
mechanical design findings. The full suite passed 40 Qt tests and 33 model
assertions. Lint remains at 25 classified static-limit warnings, with no new
warning categories.

The user will verify real keyboard navigation and the updated interface after
deployment. Native screen-reader interoperability and RTL are not claimed from
the isolated harness alone. Publishing remains paused.
