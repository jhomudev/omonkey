# Omonkey

![Omonkey's sound picker inside the Omarchy bar](preview.png)

Keyboard sounds for Omarchy: choose a sound, download another, and switch
feedback on or off. A native QML bar panel controls a small C++ daemon.

## Install

### Binary bundle (Arch Linux / Omarchy, x86_64)

The [0.3.0 release](https://github.com/jhomudev/omonkey/releases/tag/v0.3.0)
includes a tarball and its SHA-256 checksum. Tagged builds and manual runs of
**Checks and binary bundle** in GitHub Actions also produce an
`omonkey-linux-x86_64` workflow artifact. These are dynamically linked Arch
builds, not portable binaries for other distributions.

**Upgrading from 0.2.0?** If `.omonkey-install` is empty, follow the
[legacy migration instructions](docs/install-ownership.md) before installing.
Do not create or edit the marker by hand.

Download both files from a trusted build, then:

```sh
sha256sum -c omonkey-<version>-linux-x86_64.tar.gz.sha256 &&
tar -xzf omonkey-<version>-linux-x86_64.tar.gz &&
cd omonkey-<version>-linux-x86_64 &&
./bin/install --prebuilt
```

Use the actual version in place of `<version>`. Runtime dependencies are
`qt6-base`, `libevdev`, `libpulse`, `wayland`, and `python`; importing packs also
requires `ffmpeg`. Omarchy and keyboard permissions are still required.
Checksums detect corruption, not a compromised download source.
The installer checks that the executable runs before changing the installation.
Review `BUILD-INFO.txt` for the build environment and linked libraries.

### Build from source

Requires Omarchy's Quickshell plugin API, a working PipeWire-Pulse or PulseAudio
server, and readable keyboard input devices. Current automated checks and bar
rendering were verified on **4.6.1-1 / Qt 6.12.1**; the initial release was tested
on **4.5.0-3**. Popup interaction and RTL coverage remain limited; see
[QML validation and its limits](docs/QML-WARNINGS.md).

Build dependencies: `base-devel`, `qt6-base`, `libevdev`, `libpulse`, `wayland`,
`python`, and `ffmpeg`. Tests additionally require `nodejs`.
Building and installing need no network access: the original recordings are vendored.

**Manual setup required:** Omarchy's standard plugin-add command installs only
the plugin source; it does not build the daemon or install its user service.
Clone this repository outside `~/.config/omarchy/plugins/` and use the installer:

```sh
git clone https://github.com/jhomudev/omonkey.git
cd omonkey
./bin/test
./bin/install
```

Maintainers can run `./bin/package` to build an offline installation bundle in
`dist/`, then `python3 tests/package.py` to verify it. Packaging never installs,
uploads, or publishes anything.

Review `bin/install` before running it. Running the installer explicitly opts in
to the user-local service, bar widget, and managed shortcut described below.
The original `local.omonkey` ID is retained for existing installations.

Installation is user-local and requires no root access. It builds the binary,
installs/enables `omonkey.service`, and adds `local.omonkey` to the bar.
The installer backs up `shell.json` before enabling the widget.
Installation requires an unlocked session. It restarts the shell to ensure
updated QML is not served from its component cache.
It also adds one managed shortcut block to `~/.config/hypr/bindings.lua`,
backing up the file, checking all effective bindings (including physical
keycode bindings and other submaps), and validating the resulting configuration.
No existing shortcut is replaced. Uninstall removes only Omonkey's block.
Installation refuses an existing unmanaged, modified, or linked
`omonkey.service`; move that unit aside explicitly before retrying.

Open the keyboard icon in the bar and enable the switch. Capture is **off on
first use**; later changes to the switch and sound selection are remembered.

## Use

Ten authentic packs from Mechvibes' default collection are included and work offline:

- EG Crystal Purple and EG Oreo.
- Cherry MX Black, Blue, and Brown, each with ABS and PBT keycaps.
- Cherry MX Red / ABS and Topre Purple Hybrid / PBT.

EG Oreo is selected on first use. These are the upstream recordings and key timings,
not synthesized approximations.

For community packs:

1. Open **Sound packs**, then click **Find sounds** to open
   [Mechvibes sound packs](https://mechvibes.com/sound-packs) in your browser.
2. Download a pack, then return to Omonkey and click **Import Mechvibes pack…**.
3. Choose its ZIP, or an extracted pack's `config.json`, then select the new sound
   under **Your sounds**. Importing does not change your current selection or volume.

Reimporting an identical pack keeps the installed copy without restarting its audio.
If its installed files are missing, changed, or replaced by links, import reports a
conflict and leaves existing files untouched. Move the conflicting path identified
by the error out of Omonkey's `sounds` directory, then retry to install a fresh copy.
Changing the source configuration (including its name or metadata) or referenced
audio creates a separate pack rather than updating the previous one.

**Sound packs** opens the library of included and imported sounds. Search by
name, preview without changing playback, use a sound, or star it as a favorite.
Use **Clear** to reset the search without changing the All/Favorites filter.
The **Favorites** filter shows only starred sounds; the main view offers quick
selection of the first four, with **View all** opening the full favorites list.
Up to 32 favorites are persisted without changing playback or volume.

Use **Rename or remove pack** (the pencil button) on an imported sound to give
it a local display name or remove it with confirmation.
Select another playback sound before removing the selected pack. Built-in packs
cannot be renamed or removed. Removal refuses unexpected files or symbolic links;
move such folders manually instead. Renaming never edits source metadata, so an
identical reimport still deduplicates. Local names are remembered for reimports.

Bundled audio and metadata come from a pinned Mechvibes commit. The build checks
their SHA-256 hashes and converts the original OGG recordings to mono 48 kHz PCM.
The binary embeds the audio and original key mappings; nothing is downloaded on
first use. Attribution and license: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Each physical key selects its own preloaded press and release segments. Mechvibes packs
use the original per-key recording timings, including letters, Space,
Enter, Backspace, modifiers, navigation, function keys, and the numeric keypad.
Keys absent from a pack fall back to its A-key press/release samples. The mapping follows
physical keyboard position, not the active layout's typed character.

**Upgrading older installations:** included Mechvibes packs now use the bundled
full press/release recordings instead of old downloaded copies. Existing files
and imported packs are not deleted. The retired synthesized presets are removed;
if one was selected, Omonkey falls back to EG Oreo, preserving volume and activation.
An existing Mechvibes or imported selection is retained.

Local import supports compatible Mechvibes packs; unsupported or malformed packs
are rejected without replacing existing sounds. No code from a pack is executed.
ZIP packs must use stored or DEFLATE compression (the defaults in most tools);
LZMA, BZip2, and Zstandard ZIP entries are rejected.

The volume slider affects only Omonkey and is remembered across restarts.
100% uses the amplified playback level; 0% silences feedback without
changing the enable switch or the system's volume. Drag and release to apply,
use the mouse wheel, or focus the slider and use arrow keys (5% steps),
Home (0%), and End (100%).

Quiet key samples are boosted automatically when a pack loads, up to 8×
(about +18 dB). Each key's press/release pair shares one gain to preserve its
balance. A soft-knee limiter controls overlapping peaks without lookahead or
extra buffering. Source audio files and system volume are not changed.

| Control | Action |
|---|---|
| Click the bar icon | Open / close the sound panel |
| Middle-click the icon | Toggle keyboard feedback |
| Super+Ctrl+Alt+K (preferred, if free) | Toggle feedback without opening the panel |
| Tab / Shift+Tab | Move between panel controls |
| Space / Enter | Activate a focused control |
| Escape | Close the panel |

The installer prints the selected shortcut. If the preferred combination is
occupied, it checks alternatives; if none are free it stops instead of
overwriting an existing binding. Reinstalling preserves the managed binding
unless a new conflict is detected.

### Pause on screen lock

Omonkey observes Hyprland's `hyprland-lock-notify-v1` Wayland protocol.
Locking immediately stops capture and closes its audio stream without changing
your saved enable preference. Unlocking resumes only when that preference is on.
Preview is also blocked while locked. An unavailable/disconnected lock monitor
fails closed: capture stays paused until a known unlocked state is established.
Lock detection uses no subprocess polling, lock-screen hooks, or logind hint assumptions.

### CLI

```sh
~/.local/bin/omonkey status
~/.local/bin/omonkey on
~/.local/bin/omonkey off
~/.local/bin/omonkey select eg-oreo
~/.local/bin/omonkey preview
~/.local/bin/omonkey preview custom-example
~/.local/bin/omonkey rename custom-example "My keyboard"
~/.local/bin/omonkey remove custom-example
~/.local/bin/omonkey keyboard all
~/.local/bin/omonkey favorite eg-oreo on
~/.local/bin/omonkey favorite eg-oreo off
~/.local/bin/omonkey release-sounds off
~/.local/bin/omonkey release-sounds on
~/.local/bin/omonkey volume 50
~/.local/bin/omonkey import ~/Downloads/keyboard-pack.zip
```

Control commands return JSON (also accepting `--json`) and exit 0 on success
or 1 on failure. Import with a path waits for conversion; the panel's file chooser
imports asynchronously. Inspect `busy` and `error` with `status`.
`ready` means the audio stream has connected, not measured latency.

Replace `custom-example` with the pack's actual ID from `status`.

### Sound on key release

**Sound settings → Sound on key release** controls key-up audio independently
of press sounds. It is on by default and persists across restarts and pack
changes. Packs without release samples disable the switch without discarding
the preference. Changing it does not restart audio or capture.

`releaseSounds` in CLI status remains the pack's capability; `releaseEnabled`
is the saved user preference. Preview still plays a press sample, so compare
this setting by typing rather than using Preview.

### Choose a keyboard

The **Keyboard** picker in **Sound settings** defaults to **All keyboards**. Select one physical
keyboard to ignore the others. The choice persists using a stable udev `by-id`
alias (or `by-path` when no `by-id` alias exists), not an unstable `eventN` number.
Devices without either alias remain available only through **All keyboards**.

Discovery reads device metadata, never opens keyboard event descriptors.
Capture remains off while disabled or locked. An unavailable selected keyboard
is never replaced with another: while enabled, Omonkey waits for it to reconnect.
`by-path` identifies the connection port, so moving a device may require choosing
it again. CLI: `omonkey keyboard by-id/usb-example-event-kbd`; use the actual
`keyboardDevices[].id` reported by `status`, or `omonkey keyboard all` to reset.

## Privacy and permissions

Global sound feedback reads Linux evdev keyboard events while the session is
unlocked, including password fields in applications. It cannot identify
sensitive fields. The lock-screen pause does not protect password fields in
an unlocked application: **switch Omonkey off when sensitive input matters.**

The daemon never records or transmits keystrokes or decodes typed text. It ignores
mouse buttons, auto-repeat, and orphan releases after enabling or input
resynchronization. A small in-memory held-key mask pairs presses and releases
per keyboard; it is discarded when capture stops. With feedback off, it closes
all keyboard descriptors; preview does not open them. Built-in sounds and local
imports do not need the network. The stack-plus button opens the Mechvibes website in your browser.

Do not run the daemon as root. If keyboard access is denied, grant access
only after understanding that membership in Linux's `input` group gives
applications broad input-device access. This installation does not change
group membership, udev rules, or system permissions.

Preferences and sounds live under `${XDG_DATA_HOME:-~/.local/share}/omonkey`.
The control socket is user-only under `$XDG_RUNTIME_DIR`.

## Architecture and performance

```text
Omarchy / Quickshell QML panel → CLI → user-only Unix socket → C++ daemon
                                                              ├─ libevdev → press
                                                              └─ PCM mixer → libpulse → PipeWire / PulseAudio
```

Qt Core/Network/DBus handles state, downloads, and the file chooser; there is no Qt Multimedia,
Electron, browser runtime, per-key IPC, file read, or subprocess. Evdev
readiness wakes the Qt event loop. The physical key code selects a segment
in a preloaded mono 48 kHz PCM bank, mixed into a persistent audio stream
with at most eight simultaneous voices.
Excess voices are dropped instead of producing delayed feedback.

The stream requests a **10 ms buffering target**, not a latency guarantee.
The server, output device, Bluetooth, scheduling, and hardware affect actual
latency; acoustic end-to-end latency has not been measured. Disabling
feedback disconnects the audio stream as well as keyboard capture.

The QML panel inherits Omarchy's theme and motion and ships English/Spanish
catalogs using Omarchy's live translation API. It polls status only while
open; CLI changes are reflected when it is next opened.

## Verify and troubleshoot

```sh
./bin/test                     # Unit, mixer, UI model, IPC, manifest checks
python3 tests/panel.py          # Optional: isolated popup renders; unlocked Hyprland required
python3 tests/bundled.py       # Source hashes and exact PCM comparison for all ten packs
python3 tests/shortcut.py      # Conflict/ownership/removal regression checks
./bin/test-lock                # Optional: real capture/audio against a mock lock server
systemctl --user status omonkey
journalctl --user -u omonkey
omarchy-shell local.omonkey open
```

If the audio server disconnects, Omonkey closes keyboard capture. While feedback
is enabled and the session is unlocked, it retries automatically, waiting up to
eight seconds between attempts. Capture resumes only after playback is ready;
there is no need to restart the service.
For a managed installation, run `./bin/install` after source changes. For an
empty ownership marker, follow the [legacy migration](docs/install-ownership.md) first.
Tests exercise lock/unlock/start-locked/disconnect events against a real
Wayland protocol fixture, without locking the user's screen.

## Remove

```sh
./bin/uninstall
```

This removes the plugin, binary, and service, while preserving downloaded
sounds and preferences. Third-party audio attribution and license:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## License

Omonkey is licensed under the [MIT License](LICENSE).
Bundled recordings, icons, and the Wayland protocol retain their upstream notices;
see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
