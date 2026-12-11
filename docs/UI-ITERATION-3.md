# Iteration 3: release-sound preference

User-approved addition: a native switch in Sound settings for sound on key
release. Preserve Omarchy styling and deploy after tests and a rollback backup.

- `releaseEnabled` is a global persisted preference, defaulting to true for
  existing and new installations. `releaseSounds` remains pack capability.
- Gate only release playback; do not change key tracking, press audio, capture,
  preview, volume, pack files or lock-screen protections.
- `release-sounds on|off` validates input and rolls back on failed persistence.
- Disable the UI switch when disconnected or when the selected pack lacks
  release samples. Preserve the preference when switching packs.
- Preview remains a press sample. Live typing is required for auditory comparison.

Verification covers default/restored state, invalid commands, failed-save
rollback, CLI status separation, UI capability gating and command wiring.
Other illustrative audio controls and publishing remain out of scope.

Validation: 42 Qt tests, 33 model assertions and daemon/CLI integration passed.
The isolated UI harness verified the disabled capability guard, saved-state
binding and `release-sounds on` command wiring. Eight-state rendering and the
mechanical design check passed; lint remains at 25 classified warnings.
The user will compare audible key-up feedback on the active installation.
