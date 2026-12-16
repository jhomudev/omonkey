# Install and uninstall ownership

Run `./bin/install` from a source checkout to build and install, or
`./bin/install --prebuilt` from a release bundle. Keep the checkout or extracted
bundle to run `./bin/uninstall` later. The ownership record is shared by both
install modes; an upgrade uses the record from the installed version, not the
contents of the incoming release.

- A fresh install refuses an existing `~/.local/bin/omonkey`, an existing
  `systemd/user/omonkey.service` under the config directory, or a nonempty
  `omarchy/plugins/local.omonkey` there. The config directory is
  `$XDG_CONFIG_HOME` (default `~/.config`). A symlink or a dangling link is not
  evidence of ownership, and managed paths through symlinked directories are
  not supported.
- The plugin's `.omonkey-install` records the SHA-256 of each installed file.
  Upgrade replaces only files that still match the record and their installed
  modes, or restores missing files. A modified or unsafe managed path blocks
  the whole upgrade before it changes installation files or runs lifecycle
  commands. Unrelated files in a managed plugin directory are left alone.
- Uninstall removes only matching files and leaves modified and unrelated
  files, downloaded sounds, and preferences in place. It doesn't disable a
  missing or replaced service unit or disable a plugin with changed assets.
  Nonempty plugin directories remain. If there are modified or unsafe managed
  paths, uninstall reports them, returns nonzero, and keeps the marker so you
  can move those files somewhere safe and retry. If the unit or plugin was
  replaced, inspect and handle its running or enabled state separately. A
  successful uninstall removes the marker.
- A missing or unsafe bindings file skips shortcut setup with a warning.
  If shortcut selection or verification fails, installation stops before
  replacing managed assets. An edited shortcut block likewise stops uninstall
  before services are disabled or managed assets removed.

**Legacy installs:** An empty `.omonkey-install` from an older release, or a
malformed or unsupported marker, does not prove ownership of any file. Neither
upgrade nor uninstall adopts it. Inspect the paths above and move the old
binary, unit, and plugin directory out of the way after handling the old
service/plugin state yourself. Keep anything you want to restore; then install
fresh. Don't create or edit the ownership marker by hand.

The record detects changes to file contents, installed modes, and unsafe file
or directory types. It isn't a signature or protection against another process
running as your user; a byte-identical replacement with the same mode is
indistinguishable from the original file. Don't run the scripts concurrently or
edit the managed paths while they're running. Systemd overrides and external
Omarchy settings are not recorded assets. Individual file replacements are
atomic, but the full operation, including service and plugin commands, is not
transactional. Installation stages the incoming files and ownership records before
changing shortcuts or stopping the service. If staging fails, it removes its
temporary files and newly created directories; retry with the same bundle.
The shell configuration backup is finished before shortcut changes. A fresh
install records its staged hashes before publishing assets; an interrupted
upgrade's record recognizes both verified old and staged contents. Retry with
the same bundle to finish, or uninstall to remove matching assets.
