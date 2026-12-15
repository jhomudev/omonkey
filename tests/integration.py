#!/usr/bin/env python3
"""Exercise the real daemon/CLI with isolated data and no keyboard capture."""
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile

binary = str(Path("build/omonkey").resolve())
# Keep the daemon's Unix socket path short even if TMPDIR is long.
with tempfile.TemporaryDirectory(prefix="omonkey-", dir="/tmp") as tmp:
    env = dict(os.environ, XDG_DATA_HOME=tmp, XDG_RUNTIME_DIR=tmp)
    daemon = subprocess.Popen([binary, "daemon"], env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True)
    try:
        initial = json.loads(daemon.stdout.readline())
        assert not initial["enabled"] and initial["keyboards"] == 0

        def command(*args, success=True):
            result = subprocess.run([binary, *args], env=env, capture_output=True,
                                    text=True, timeout=10)
            assert result.returncode == (0 if success else 1), result.stderr + result.stdout
            return json.loads(result.stdout)

        assert len(initial["packs"]) == 10
        assert all(pack["builtin"] and pack["installed"] for pack in initial["packs"])
        assert initial["selected"] == "eg-oreo"
        assert initial["releaseEnabled"] is True
        released = command("release-sounds", "off")
        assert released["releaseEnabled"] is False and released["releaseSounds"] is True
        assert released["selected"] == initial["selected"] and released["keyboards"] == 0
        assert not command("release-sounds", "invalid", success=False)["ok"]
        assert command("release-sounds", "on")["releaseEnabled"] is True
        assert command("favorite", "eg-oreo", "on")["favorites"] == ["eg-oreo"]
        assert command("favorite", "eg-oreo", "on")["favorites"] == ["eg-oreo"]
        assert not command("favorite", "eg-oreo", "invalid", success=False)["ok"]
        assert command("favorite", "eg-oreo", "off")["favorites"] == []
        assert initial["keyboardSelection"] == "all"
        keyboard = "by-id/usb-" + "a" * 80 + "-event-kbd"
        assert command("keyboard", keyboard)["keyboardSelection"] == keyboard
        assert command("status")["keyboards"] == 0
        assert not command("keyboard", "../event0", success=False)["ok"]
        assert command("keyboard", "all")["keyboardSelection"] == "all"
        assert command("select", "cherrymx-blue-abs")["selected"] == "cherrymx-blue-abs"
        assert command("volume", "30")["volume"] == 30
        assert not command("volume", "101", success=False)["ok"]
        assert command("volume", "100")["volume"] == 100
        assert not command("select", "../../bad", success=False)["ok"]
        assert not command("download", "unknown", success=False)["busy"]
        assert not command("off")["enabled"]
        assert not command("daemon", success=False)["ok"]
        path = f"{tmp}/omonkey-{os.getuid()}.sock"
        assert (os.stat(path).st_mode & 0o077) == 0
        for payload in [b'{"not":"an array"}\n', b'[2]\n', b'["off", "extra", "extra"]\n']:
            with socket.socket(socket.AF_UNIX) as client:
                client.settimeout(3)
                client.connect(path)
                client.sendall(payload)
                assert not json.loads(client.recv(4096))["ok"]
        with socket.socket(socket.AF_UNIX) as client:
            client.settimeout(3)
            client.connect(path)
            client.sendall(b'["sta')
            client.sendall(b'tus"]\n')
            assert json.loads(client.recv(4096))["ok"]
        with socket.socket(socket.AF_UNIX) as client:
            client.settimeout(3)
            client.connect(path)
            client.sendall(b"x" * 16385)
            assert client.recv(4096) == b""
        status = command("status")
        assert status["keyboards"] == 0
        assert not status["importing"] and not status["downloading"]
        selected = status["selected"]
        assert not command("import", "/does/not/exist", success=False)["ok"]
        assert not command("select", "x" * 2000, success=False)["ok"]
        assert command("import", "x" * 2000, success=False)["error"]

        if shutil.which("ffmpeg") and shutil.which("python3"):
            import wave
            pack = Path(tmp) / "pack"
            pack.mkdir()
            with wave.open(str(pack / "sound.wav"), "wb") as wav:
                wav.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
                wav.writeframes((1000).to_bytes(2, "little", signed=True) * 48000)
            (pack / "config.json").write_text(json.dumps({
                "config_version": "2", "name": "Integration <pack>",
                "definition_method": "single", "audio_file": "sound.wav",
                "definitions": {"KeyA": {"timing": [[0, 100], [100, 200]]},
                                "Space": {"timing": [[200, 300], [300, 400]]}},
            }))
            imported = command("import", str(pack))
            assert imported["ok"] and not imported["busy"] and not imported["importing"]
            assert imported["selected"] == selected
            custom = [row for row in imported["packs"] if row.get("imported")]
            assert len(custom) == 1, imported["packs"]
            assert custom[0]["name"] == "Integration <pack>"
            assert custom[0]["releaseSounds"]
            base = Path(tmp) / "omonkey" / "sounds" / custom[0]["id"]
            assert (base / "sound.wav").is_file() and (base / "keys.json").is_file()
            assert not list((Path(tmp) / "omonkey" / "sounds").glob(".import-*"))
            snapshot = {name: (base / name).read_bytes()
                        for name in ("sound.wav", "keys.json", "pack.json")}
            marker = base / "keep.txt"
            marker.write_text("Do not replace the installed folder")
            again = command("import", str(pack))
            assert again["ok"] and again["selected"] == selected
            assert len([row for row in again["packs"] if row.get("imported")]) == 1
            assert marker.read_text() == "Do not replace the installed folder"

            def conflict():
                failed = command("import", str(pack), success=False)
                assert "conflicts with this import" in failed["error"], failed
                assert not failed["busy"] and not failed["importing"]
                assert failed["selected"] == selected
                assert not list(base.parent.glob(".import-*"))

            for name, content in snapshot.items():
                target = base / name
                target.unlink()
                conflict()
                assert not target.exists()
                target.write_bytes(b"corrupted")
                conflict()
                assert target.read_bytes() == b"corrupted"
                target.unlink()
                target.mkdir()
                conflict()
                assert target.is_dir()
                target.rmdir()
                external = Path(tmp) / ("external-" + name)
                external.write_bytes(content)
                target.symlink_to(external)
                conflict()
                assert target.is_symlink() and external.read_bytes() == content
                target.unlink()
                target.write_bytes(content)

            # Even valid JSON with changed metadata is not an identical copy.
            metadata = json.loads(snapshot["pack.json"])
            (base / "pack.json").write_text(json.dumps({**metadata, "name": "Other"}))
            conflict()
            assert json.loads((base / "pack.json").read_text())["name"] == "Other"
            (base / "pack.json").write_bytes(snapshot["pack.json"])

            saved = base.with_name("saved-pack")
            base.rename(saved)
            base.write_text("Occupied destination")
            conflict()
            assert base.read_text() == "Occupied destination"
            base.unlink()
            base.symlink_to(saved, target_is_directory=True)
            conflict()
            assert base.is_symlink()
            base.unlink()
            base.symlink_to(base.parent / "missing-pack", target_is_directory=True)
            conflict()
            assert base.is_symlink() and not base.exists()
            base.unlink()
            saved.rename(base)
            recovered = command("import", str(pack))
            assert recovered["ok"] and marker.exists()
            assert all((base / name).read_bytes() == data for name, data in snapshot.items())
            identity = custom[0]["id"]
            renamed = command("rename", identity, "My <keyboard> & sounds")
            assert renamed["selected"] == selected
            assert next(row for row in renamed["packs"] if row["id"] == identity)["name"] == "My <keyboard> & sounds"
            assert command("import", str(pack))["ok"], "Renaming must not break deduplication"
            assert (base / "pack.json").read_bytes() == snapshot["pack.json"]
            assert not command("rename", identity, "", success=False)["ok"]
            assert not command("rename", "eg-oreo", "No", success=False)["ok"]
            assert not command("remove", "eg-oreo", success=False)["ok"]
            command("select", identity)
            assert not command("remove", identity, success=False)["ok"]
            command("select", selected)
            assert not command("remove", identity, success=False)["ok"], "Unknown files must survive"
            marker.unlink()
            assert identity in command("favorite", identity, "on")["favorites"]
            removed = command("remove", identity)
            assert identity not in removed["favorites"]
            assert removed["selected"] == selected and not base.exists()
            assert not any(row["id"] == identity for row in removed["packs"])
        print("Daemon/CLI integration: all checks passed; capture remained off")
    finally:
        daemon.terminate()
        daemon.communicate(timeout=5)
