# Omonkey

<!-- impeccable:product-schema 1 -->

## Platform

Linux desktop: an Omarchy shell plugin, not a website or standalone window.

## Stack

C++ / Qt 6 Core daemon, libpulse PCM audio, libevdev keyboard capture, QML panel inside the
existing Quickshell process. Proposed stack accepted when the user authorized
implementation. Work in this repository.

## Product Purpose

Provide audible keyboard feedback throughout the desktop, similar to Mechvibes.
The MVP selects installed sounds, downloads additional sounds, and switches
global keyboard feedback on or off.
Ten authentic packs from Mechvibes' default collection ship offline. A stack-plus icon button beside the sound
selector opens https://mechvibes.com/sound-packs in the user's browser; downloaded
community packs can then be imported into Omonkey. No embedded online catalog.

## Capabilities and Constraints

- Fast feedback is a priority; measured latency is not yet established.
- Global keyboard access is explicitly authorized.
- Never store or transmit keystrokes.
- Capture is initially off.
- Omonkey-only volume from 0–100%, persisted without changing system volume;
  100% uses the amplified playback level. Quiet keys receive bounded automatic
  gain, preserving the balance between their press and release recordings.
- Physical-key sound mapping: original Mechvibes press/release recordings and
  timings for all ten built-in packs; no synthesized default sounds.
- Distinct per-key release sounds, with repeats and unmatched releases ignored.
- Independent persisted release-sound preference, on by default; press playback
  and capture behavior are unchanged when release sounds are disabled.
- A conflict-checked global toggle shortcut; never replace an existing shortcut.
- Automatically pause keyboard capture/audio while locked or lock state is
  unknown; resume only if the user's saved enable preference remains on.
- Local import of compatible Mechvibes packs from ZIP files or extracted configs.
- Imported-pack management: local display names, preview without changing playback,
  and confirmed removal of non-selected imported packs; built-ins stay protected.
- Persistent single-keyboard filtering through stable udev aliases, with no fallback
  to other keyboards when the selected device is unavailable.
- Offline binary installation bundles for Arch Linux / Omarchy on x86_64.
- Persistent favorites (up to 32) and local case-insensitive name search.
- Playback, library and settings use Omarchy's native design above screenshot
  styling. Additional audio controls shown in references are not implemented.

## Brand Commitments

The user named the plugin **Omonkey**.
