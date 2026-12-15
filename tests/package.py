#!/usr/bin/env python3
"""Check the built bundle without touching the user's installation."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile

version = json.loads(Path("manifest.json").read_text())["version"]
name = f"omonkey-{version}-linux-x86_64"
archive = Path("dist") / f"{name}.tar.gz"
expected = archive.with_suffix(".gz.sha256").read_text().split()[0]
assert hashlib.sha256(archive.read_bytes()).hexdigest() == expected
with tempfile.TemporaryDirectory(prefix="omonkey-package-") as tmp:
    with tarfile.open(archive) as bundle:
        # Our own generated archive must contain only files/directories under one root.
        for member in bundle.getmembers():
            assert member.name == name or member.name.startswith(name + "/")
            assert ".." not in Path(member.name).parts
            assert member.isfile() or member.isdir()
        bundle.extractall(tmp, filter="data")
    root = Path(tmp) / name
    for file in ("bin/install", "bin/uninstall", "build/omonkey", "Panel.qml",
                 "Playback.qml", "Library.qml", "Settings.qml", "OmonkeyText.qml", "OmonkeyButton.qml",
                 "Model.js", "manifest.json", "tools/shortcut.py",
                 "i18n/en.json", "i18n/es.json", "systemd/omonkey.service",
                 "BUILD-INFO.txt", "LICENSE", "THIRD_PARTY_NOTICES.md", "docs/install-ownership.md"):
        assert (root / file).is_file(), file
    assert not (root / "bin/build").exists()
    result = subprocess.run([str(root / "build/omonkey"), "--help"],
                            capture_output=True, text=True, timeout=10, check=True)
    assert result.stdout.splitlines()[0] == f"Omonkey {version}"
    for script in ("install", "uninstall"):
        subprocess.run(["bash", "-n", str(root / "bin" / script)], check=True)
    # Invalid arguments must fail before any installation side effects.
    failed = subprocess.run(["bash", str(root / "bin/install"), "--invalid"],
                            capture_output=True, text=True, timeout=10)
    assert failed.returncode != 0 and "Usage:" in failed.stderr
    # A locked-session stub stops before writes, but only after prebuilt validation.
    fake = Path(tmp) / "commands"
    fake.mkdir()
    hyprctl = fake / "hyprctl"
    hyprctl.write_text('#!/bin/sh\nprintf \'%s\\n\' \'{"locked":true}\'\n')
    hyprctl.chmod(0o755)
    config = Path(tmp) / "untouched-config"
    env = dict(os.environ, PATH=str(fake) + ":" + os.environ["PATH"],
               HOME=str(Path(tmp) / "home"), XDG_CONFIG_HOME=str(config))
    failed = subprocess.run(["bash", str(root / "bin/install"), "--prebuilt"],
                            env=env, capture_output=True, text=True, timeout=10)
    assert failed.returncode != 0 and "Unlock the screen" in failed.stderr, failed.stderr
    assert not config.exists()
    # An unowned service or an ambiguous legacy marker blocks installation
    # before writes or service lifecycle commands.
    hyprctl.write_text('#!/bin/sh\nprintf \'%s\\n\' \'{"locked":false}\'\n')
    for name, script in {
        "omarchy": '#!/bin/sh\nexit 0\n',
        "systemctl": '#!/bin/sh\ntouch "$HOME/systemctl-called"\nexit 91\n',
    }.items():
        command = fake / name
        command.write_text(script)
        command.chmod(0o755)
    for label, legacy, linked in (
        ("unmanaged", False, False),
        ("linked", False, True),
        ("legacy", True, False),
    ):
        home = Path(tmp) / label
        config = home / ".config"
        unit = config / "systemd/user/omonkey.service"
        unit.parent.mkdir(parents=True)
        original = b"[Service]\nExecStart=/unrelated/service\n"
        if linked:
            external = home / "external.service"
            external.write_bytes(original)
            unit.symlink_to(external)
        else:
            unit.write_bytes(original)
        plugin = config / "omarchy/plugins/local.omonkey"
        if legacy:
            plugin.mkdir(parents=True)
            (plugin / ".omonkey-install").touch()
        env.update(HOME=str(home), XDG_CONFIG_HOME=str(config))
        failed = subprocess.run(["bash", str(root / "bin/install"), "--prebuilt"],
                                env=env, capture_output=True, text=True, timeout=10)
        message = ("Unrecognized Omonkey ownership marker" if legacy else "omonkey.service already exists")
        assert failed.returncode != 0 and message in failed.stderr, failed.stderr
        assert unit.read_bytes() == original and unit.is_symlink() == linked
        assert not (home / ".local").exists(), label
        assert not (home / "systemctl-called").exists(), label
        assert not (plugin / "Panel.qml").exists(), label
print("Release bundle: checksum, contents, executable and installer arguments passed")
