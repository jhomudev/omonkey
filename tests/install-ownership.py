#!/usr/bin/env python3
"""Exercise the public scripts with fake commands and a disposable installation."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]
INSTALLED = "Omonkey installed. Open its keyboard icon in the bar. First use starts off; existing preferences are preserved.\n"
REMOVED = "Omonkey removed. Downloaded sounds and preferences were preserved.\n"


class InstallOwnership(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="omonkey-ownership-")
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.home = root / "home"
        self.home.mkdir()
        self.config = self.home / "custom-config"
        self.plugin = self.config / "omarchy/plugins/local.omonkey"
        self.marker = self.plugin / ".omonkey-install"
        self.unit = self.config / "systemd/user/omonkey.service"
        self.binary = self.home / ".local/bin/omonkey"
        self.bindings = self.config / "hypr/bindings.lua"
        self.log = root / "calls"
        self.source = root / "release"
        for name in ("bin/install", "bin/uninstall", "tools/shortcut.py", "systemd/omonkey.service",
                     "manifest.json", "Model.js", "Panel.qml", "Playback.qml", "Library.qml",
                     "Settings.qml", "OmonkeyText.qml", "OmonkeyButton.qml", "LICENSE",
                     "THIRD_PARTY_NOTICES.md", "i18n/en.json", "i18n/es.json"):
            dst = self.source / name
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(REPO / name, dst)
        self.put(self.source / "build/omonkey", "#!/bin/sh\nexit 0\n").chmod(0o755)
        self.put(self.source / "bin/build", '#!/bin/sh\necho build >> "$CALLS"\n').chmod(0o755)
        commands = root / "commands"
        for name in ("systemctl", "omarchy", "omarchy-shell", "hyprctl"):
            self.put(commands / name, '''#!/bin/sh
name=${0##*/}
if [ "$name $*" = "${FAIL_COMMAND:-}" ]; then echo "lifecycle failed" >&2; exit 37; fi
case "$name $*" in
 'hyprctl -j locked') echo '{"locked":false}';;
 'hyprctl configerrors') ;;
 'hyprctl -j binds') if [ "${AVAILABLE:-}" = 1 ]; then
     if grep -qx 'hyprctl reload' "$CALLS" 2>/dev/null; then
       echo '[{"modmask":76,"key":"k","description":"Toggle Omonkey keyboard sounds"}]'
     else echo '[]'; fi
     exit 0
   fi
   echo '[{"modmask":76,"key":"k"},{"modmask":69,"key":"k"},{"modmask":76,"key":"m"},{"modmask":76,"key":"f12"}]';;
 'systemctl --user is-active omonkey.service') echo "$name $*" >> "$CALLS"
   echo "${UNIT_STATE:-inactive}"; exit "${QUERY_STATUS:-4}";;
 'systemctl --user stop omonkey.service') echo "$name $*" >> "$CALLS"; echo 'stop failed' >&2; exit 1;;
 'omarchy plugin validate .') ;;
 *) echo "$name $*" >> "$CALLS";;
esac
''').chmod(0o755)
        self.env = dict(os.environ, HOME=str(self.home), XDG_CONFIG_HOME=str(self.config),
                        PATH=str(commands) + os.pathsep + os.environ["PATH"], CALLS=str(self.log))

    def put(self, path, text):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def invoke(self, script, *args):
        return subprocess.run(["bash", str(self.source / "bin" / script), *args], env=self.env,
                              cwd=self.home, capture_output=True, text=True, timeout=10)

    def expect(self, result, code, stdout, stderr):
        self.assertEqual((result.returncode, result.stdout, result.stderr), (code, stdout, stderr))

    def snapshot(self):
        return {str(p.relative_to(self.home)): (p.lstat().st_mode, os.readlink(p) if p.is_symlink()
                                                else p.read_bytes() if p.is_file() else None)
                for p in self.home.rglob("*")}

    def calls(self):
        return self.log.read_text() if self.log.exists() else ""

    def install(self, *args):
        self.expect(self.invoke("install", *args), 0, INSTALLED,
                    f"Omonkey: bindings file not found: {self.bindings}\n"
                    "Warning: Omonkey was installed, but its optional shortcut was not installed.\n")

    def test_help_and_invalid_uninstall_leave_installation_intact(self):
        self.install("--prebuilt")
        before = self.snapshot(), self.calls()
        self.expect(self.invoke("install", "--help"), 0, "Usage: ./bin/install [--prebuilt]\n"
                    "Install or update Omonkey. Use --prebuilt only with a release bundle.\n", "")
        self.expect(self.invoke("uninstall", "--help"), 0, "Usage: ./bin/uninstall\n"
                    "Remove Omonkey without deleting preferences or downloaded sounds.\n", "")
        self.expect(self.invoke("uninstall", "--invalid"), 1, "", "Usage: ./bin/uninstall\n")
        self.assertEqual((self.snapshot(), self.calls()), before)

    def test_hidden_checkout_from_home(self):
        checkout = self.home / ".local/share/omonkey-setup/source"
        checkout.parent.mkdir(parents=True)
        self.source.rename(checkout)
        self.source = checkout
        prefs = self.put(self.home / ".local/share/omonkey/preferences.json", "keep")
        self.install()
        self.install()
        self.expect(self.invoke("uninstall"), 0, REMOVED, "")
        self.assertEqual(prefs.read_text(), "keep")
        self.assertFalse(list(self.home.glob("omonkey*")))

    def test_options_and_clean_upgrade(self):
        self.expect(self.invoke("install", "--invalid"), 1, "", "Usage: ./bin/install [--prebuilt]\n")
        self.assertEqual((self.snapshot(), self.calls()), ({}, ""))
        self.install()  # The no-argument source build path is still supported.
        self.assertTrue(self.calls().startswith("build\n"))
        self.assertNotIn("systemctl --user stop", self.calls())
        self.assertTrue(os.access(self.binary, os.X_OK))
        unknown = self.put(self.plugin / "i18n/custom.json", "unknown")
        panel = self.source / "Panel.qml"
        panel.write_text("updated")
        (self.source / "systemd/omonkey.service").write_text("updated unit")
        self.install("--prebuilt")
        self.assertEqual(self.calls().count("build\n"), 1)
        self.assertIn("systemctl --user stop omonkey.service\n", self.calls())
        self.assertEqual((self.plugin / "Panel.qml").read_text(), "updated")
        self.assertEqual(self.unit.read_text(), "updated unit")
        self.expect(self.invoke("uninstall"), 0, REMOVED, "")
        self.assertEqual((self.binary.exists(), self.unit.exists(), self.marker.exists()), (False,) * 3)
        self.assertEqual(list(self.plugin.rglob("*")), [unknown.parent, unknown])
        self.assertEqual(unknown.read_text(), "unknown")
        self.assertIn("systemctl --user disable --now omonkey.service\n", self.calls())

    def test_legacy_marker_does_not_confer_ownership(self):
        self.put(self.marker, "")
        self.put(self.binary, "unknown binary")
        self.put(self.plugin / "Panel.qml", "unknown panel")
        self.put(self.unit, (self.source / "systemd/omonkey.service").read_text())
        before = self.snapshot()
        for script, args in (("install", ("--prebuilt",)), ("uninstall", ())):
            with self.subTest(script=script):
                self.expect(self.invoke(script, *args), 1, "",
                            "Unrecognized Omonkey ownership marker; no installation files changed.\n")
                self.assertEqual((self.snapshot(), self.calls()), (before, ""))

    def test_unmanaged_dangling_binary_is_not_replaced(self):
        self.binary.parent.mkdir(parents=True)
        self.binary.symlink_to(self.home / "missing")
        before = self.snapshot()
        self.expect(self.invoke("install", "--prebuilt"), 1, "",
                    "An unmanaged omonkey binary already exists; move it before installing.\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, ""))

    def test_unmanaged_conflict_order(self):
        panel = self.plugin / "Panel.qml"
        for path in (self.binary, panel, self.unit):
            self.put(path, "unmanaged")
        for path, prefix in ((self.binary, "An unmanaged omonkey binary"),
                             (panel, "An unmanaged local.omonkey plugin"),
                             (self.unit, "An unmanaged or modified omonkey.service")):
            before = self.snapshot()
            self.expect(self.invoke("install", "--prebuilt"), 1, "",
                        prefix + " already exists; move it before installing.\n")
            self.assertEqual((self.snapshot(), self.calls()), (before, ""))
            path.unlink()

    def test_modified_assets_block_upgrade_and_are_preserved_on_uninstall(self):
        self.install("--prebuilt")
        self.put(self.binary, "replacement binary")
        self.put(self.unit, "replacement service")
        panel = self.plugin / "Panel.qml"
        panel.unlink()
        panel.symlink_to(self.binary)
        before, calls = self.snapshot(), self.calls()
        conflicts = "".join(f"Omonkey: preserving modified or unsafe asset: {p}\n"
                            for p in (self.binary, self.unit, panel))
        self.expect(self.invoke("install", "--prebuilt"), 1, "", conflicts)
        self.assertEqual((self.snapshot(), self.calls()), (before, calls))
        self.expect(self.invoke("uninstall"), 1, "", conflicts)
        self.assertEqual(self.calls(), calls)
        for p in (self.binary, self.unit, panel, self.marker):
            self.assertEqual(self.snapshot()[str(p.relative_to(self.home))], before[str(p.relative_to(self.home))])
        self.assertFalse((self.plugin / "Model.js").exists())

    def test_symlinked_plugin_parent_is_not_traversed(self):
        target = self.home / "outside"
        target.mkdir()
        parent = self.plugin.parent
        parent.parent.mkdir(parents=True)
        parent.symlink_to(target, target_is_directory=True)
        before = self.snapshot()
        self.expect(self.invoke("install", "--prebuilt"), 1, "",
                    f"Omonkey: unsafe directory: {parent}\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, ""))

    def test_locale_changes_and_pending_disable(self):
        old = self.put(self.source / "i18n/fr.json", "old")
        self.install("--prebuilt")
        self.assertEqual((self.plugin / "i18n/fr.json").read_text(), "old")
        old.unlink()
        self.put(self.source / "i18n/de.json", "new")
        collision = self.put(self.plugin / "i18n/de.json", "user locale")
        before, calls = self.snapshot(), self.calls()
        self.expect(self.invoke("install", "--prebuilt"), 1, "",
                    f"Omonkey: preserving modified or unsafe asset: {collision}\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, calls))
        collision.unlink()
        self.install("--prebuilt")
        self.assertFalse((self.plugin / "i18n/fr.json").exists())
        locale = self.plugin / "i18n/de.json"
        self.assertEqual(locale.read_text(), "new")
        (self.source / "i18n/de.json").unlink()  # Uninstall follows the installed marker.
        locale.write_text("edited")
        self.expect(self.invoke("uninstall"), 1, "", f"Omonkey: preserving modified or unsafe asset: {locale}\n")
        self.assertNotIn("plugin disable", self.calls())
        for name in ("manifest.json", "Panel.qml"):
            self.assertEqual((self.plugin / name).read_bytes(), (self.source / name).read_bytes())
        locale.unlink()
        self.expect(self.invoke("uninstall"), 0, REMOVED, "")
        self.assertEqual(self.calls().count("plugin disable local.omonkey"), 1)

    def check_fresh_stage_failure(self, target):
        self.put(self.bindings, "-- keep my bindings\n")
        self.put(self.config / "omarchy/shell.json", "{}\n")
        before = self.snapshot()
        hooks = self.source / "hooks"
        self.put(hooks / "sitecustomize.py", '''import os, tempfile
original = tempfile.NamedTemporaryFile
def inject(*args, **kw):
    if str(kw.get("dir")) == os.getenv("FAIL_DIR"):
        raise OSError("stage failed")
    return original(*args, **kw)
tempfile.NamedTemporaryFile = inject
''')
        self.env.update(PYTHONPATH=str(hooks), FAIL_DIR=str(target), AVAILABLE="1")
        failed = self.invoke("install", "--prebuilt")
        self.assertEqual((failed.returncode, failed.stderr), (1, "stage failed\n"))
        self.assertEqual(self.bindings.read_bytes(), b"-- keep my bindings\n")
        self.assertEqual((failed.stdout, self.calls()), ("", ""))
        self.assertEqual(self.snapshot(), before)
        del self.env["FAIL_DIR"]
        self.expect(self.invoke("install", "--prebuilt"), 0,
                    "Omonkey shortcut: SUPER + CTRL + ALT + K\n" + INSTALLED, "")
        self.assertTrue(self.marker.is_file())
        self.assertEqual(self.bindings.read_text().count("-- >>> Omonkey shortcut"), 1)
        self.assertEqual(self.calls().splitlines(), ["hyprctl reload", "systemctl --user daemon-reload",
                         "systemctl --user enable --now omonkey.service", "omarchy-shell shell rescanPlugins",
                         "omarchy plugin enable local.omonkey", "omarchy restart shell"])

    def test_fresh_binary_stage_failure(self):
        self.check_fresh_stage_failure(self.binary.parent)

    def test_fresh_plugin_stage_failure(self):
        self.plugin.mkdir(parents=True)  # A pre-existing empty plugin directory belongs to the user.
        self.check_fresh_stage_failure(self.plugin)

    def test_failed_stage_and_partial_replace_are_retryable(self):
        self.install("--prebuilt")
        calls = self.calls()
        for name in ("Model.js", "Panel.qml"):
            (self.source / name).write_text("updated")
        hooks = self.source / "hooks"
        self.put(hooks / "sitecustomize.py", '''import os, pathlib, tempfile
orig, replace = tempfile.NamedTemporaryFile, pathlib.Path.replace
def stage(*a, **kw):
    if os.getenv("FAULT") == "stage" and pathlib.Path(kw["dir"]).name == "local.omonkey":
        raise OSError("stage failed")
    return orig(*a, **kw)
def publish(self, dst):
    if os.getenv("FAULT") == "publish" and dst.name == "Panel.qml": raise OSError("publish failed")
    return replace(self, dst)
tempfile.NamedTemporaryFile, pathlib.Path.replace = stage, publish
''')
        self.env.update(PYTHONPATH=str(hooks), FAULT="stage")
        self.expect(self.invoke("install", "--prebuilt"), 1, "", "stage failed\n")
        self.assertEqual(self.calls(), calls)
        self.env["FAULT"] = "publish"
        result = self.invoke("install", "--prebuilt")
        self.assertEqual(result.returncode, 1)
        self.assertIn("publish failed\n", result.stderr)
        self.assertEqual((self.plugin / "Model.js").read_text(), "updated")
        del self.env["FAULT"]
        self.install("--prebuilt")
        self.assertEqual((self.plugin / "Panel.qml").read_text(), "updated")

    def fault_setup(self, fault):
        self.put(self.bindings, "-- original\n")
        self.put(self.config / "omarchy/shell.json", "private").chmod(0o600)
        hooks = self.source / "hooks"
        self.put(hooks / "sitecustomize.py", '''import os, pathlib, time
read, replace = pathlib.Path.read_bytes, pathlib.Path.replace
def read_bytes(self):
    if self.name == "shell.json" and os.getenv("FAULT") == "read": raise OSError("read failed")
    return read(self)
def publish(self, dst):
    if dst.name == os.getenv("FAULT"): raise OSError("publish failed")
    return replace(self, dst)
pathlib.Path.read_bytes, pathlib.Path.replace = read_bytes, publish
if os.getenv("FAULT") == "collision": time.time_ns = lambda: 123
''')
        self.env.update(PYTHONPATH=str(hooks), FAULT=fault, AVAILABLE="1")

    def check_prepare_failure(self, fault, diagnostic):
        self.fault_setup(fault)
        collision = self.put(self.config / "omarchy/shell.json.omonkey-123.bak", "not ours")
        before = self.snapshot()
        self.expect(self.invoke("install", "--prebuilt"), 1, "", diagnostic or
                    f"[Errno 17] File exists: '{collision}'\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, ""))
        del self.env["FAULT"]
        self.expect(self.invoke("install", "--prebuilt"), 0, "Omonkey shortcut: SUPER + CTRL + ALT + K\n" + INSTALLED, "")
        self.assertEqual(collision.read_text(), "not ours")
        backup, = (p for p in collision.parent.glob("shell.json.*.bak") if p != collision)
        self.assertEqual((backup.read_bytes(), backup.stat().st_mode & 0o777), (b"private", 0o600))

    def test_backup_read_failure(self):
        self.check_prepare_failure("read", "read failed\n")

    def test_backup_write_collision(self):
        self.check_prepare_failure("collision", None)

    def test_marker_publish_failure(self):
        self.check_prepare_failure(".omonkey-install", "publish failed\n")

    def check_fresh_partial(self, retry):
        self.fault_setup("Panel.qml")
        status = "Omonkey shortcut: SUPER + CTRL + ALT + K\n"
        self.expect(self.invoke("install", "--prebuilt"), 1, status, "publish failed\n")
        self.assertTrue(self.marker.is_file() and self.binary.is_file())
        self.assertFalse((self.plugin / "Panel.qml").exists())
        self.assertEqual(self.calls(), "hyprctl reload\n")
        other = self.put(self.plugin / "my-file", "keep")
        del self.env["FAULT"]
        if retry:
            self.expect(self.invoke("install", "--prebuilt"), 0, status + INSTALLED, "")
            self.assertEqual((self.plugin / "Panel.qml").read_bytes(), (self.source / "Panel.qml").read_bytes())
        self.expect(self.invoke("uninstall"), 0, "Omonkey shortcut removed.\n" + REMOVED, "")
        self.assertFalse(any(p.exists() for p in (self.marker, self.binary, self.unit)))
        self.assertNotIn("Omonkey", self.bindings.read_text())
        self.assertEqual(list(self.plugin.iterdir()), [other])
        self.assertEqual(other.read_text(), "keep")

    def test_fresh_partial_retry(self):
        self.check_fresh_partial(True)

    def test_fresh_partial_uninstall(self):
        self.check_fresh_partial(False)

    def test_missing_unit_rejects_active_daemon_or_query_error(self):
        self.install("--prebuilt")
        self.unit.unlink()
        before = self.snapshot()
        query = "systemctl --user is-active omonkey.service\n"
        for state, status in (("active", "0"), ("inactive", "1"), ("deactivating", "3")):
            with self.subTest(state=state):
                calls = self.calls()
                self.env.update(UNIT_STATE=state, QUERY_STATUS=status)
                self.expect(self.invoke("uninstall"), 1, "",
                            "Cannot confirm omonkey.service is inactive; uninstall can be retried.\n")
                self.assertEqual((self.snapshot(), self.calls()), (before, calls + query))

    def test_upgrade_checks_missing_unit_before_changes(self):
        self.install("--prebuilt")
        self.unit.unlink()
        self.put(self.config / "omarchy/shell.json", "{}")
        before = self.snapshot()
        for state, status in (("active", "0"), ("inactive", "1"), ("deactivating", "3")):
            self.env.update(UNIT_STATE=state, QUERY_STATUS=status)
            calls = self.calls()
            self.expect(self.invoke("install", "--prebuilt"), 1, "",
                        "Cannot confirm omonkey.service is inactive; upgrade can be retried.\n")
            self.assertEqual((self.snapshot(), self.calls()),
                             (before, calls + "systemctl --user is-active omonkey.service\n"))
        self.env.update(UNIT_STATE="inactive", QUERY_STATUS="3")
        self.install("--prebuilt")
        self.assertTrue(self.unit.is_file())

    def test_missing_panel_still_disables_verified_plugin(self):
        self.install("--prebuilt")
        (self.plugin / "Panel.qml").unlink()
        self.env["FAIL_COMMAND"] = "omarchy plugin disable local.omonkey"
        before, calls = self.snapshot(), self.calls()
        self.expect(self.invoke("uninstall"), 37, "", "lifecycle failed\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, calls))
        del self.env["FAIL_COMMAND"]
        self.expect(self.invoke("uninstall"), 0, REMOVED, "")
        self.assertEqual(self.calls().count("omarchy plugin disable local.omonkey\n"), 1)
        self.assertFalse(self.marker.exists())

    def test_uninstall_retries_failed_reload_after_unit_removal(self):
        self.install("--prebuilt")
        self.env["FAIL_COMMAND"] = "systemctl --user daemon-reload"
        self.expect(self.invoke("uninstall"), 37, "", "lifecycle failed\n")
        self.assertFalse(self.unit.exists())
        self.assertTrue(self.marker.is_file())
        calls = self.calls()
        del self.env["FAIL_COMMAND"]
        self.expect(self.invoke("uninstall"), 0, REMOVED, "")
        self.assertEqual(self.calls(), calls + "systemctl --user is-active omonkey.service\n"
                         "systemctl --user daemon-reload\n")
        self.assertFalse(self.marker.exists())

    def test_lifecycle_failure(self):
        self.env["FAIL_COMMAND"] = "systemctl --user daemon-reload"
        self.expect(self.invoke("install", "--prebuilt"), 37, "", "lifecycle failed\n")
        self.assertEqual(self.calls(), "")
        del self.env["FAIL_COMMAND"]
        self.install("--prebuilt")

    def test_edited_shortcut_rejects_uninstall(self):
        self.install("--prebuilt")
        self.put(self.bindings, "-- >>> Omonkey shortcut\nmodified\n-- <<< Omonkey shortcut\n")
        before, calls = self.snapshot(), self.calls()
        self.expect(self.invoke("uninstall"), 1, "", "Modified Omonkey shortcut block; no changes made.\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, calls))

    def test_shortcut_conflicts_reject_before_install(self):
        self.put(self.bindings, "-- user bindings\n")
        self.put(self.config / "omarchy/shell.json", "{}")
        before = self.snapshot()
        self.expect(self.invoke("install", "--prebuilt"), 1, "",
                    "No unused Omonkey shortcut found. Existing shortcuts were not replaced.\n")
        self.assertEqual((self.snapshot(), self.calls()), (before, ""))
        self.assertEqual(self.bindings.read_text(), "-- user bindings\n")
        self.assertEqual(list(self.bindings.parent.iterdir()), [self.bindings])
        self.assertFalse(self.marker.exists())


if __name__ == "__main__":
    unittest.main()
