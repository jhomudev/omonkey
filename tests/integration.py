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
with tempfile.TemporaryDirectory(prefix="omonkey-", dir="/tmp/opencode") as tmp:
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
            again = command("import", str(pack))
            assert again["ok"] and again["selected"] == selected
            assert len([row for row in again["packs"] if row.get("imported")]) == 1
        print("Daemon/CLI integration: all checks passed; capture remained off")
    finally:
        daemon.terminate()
        daemon.communicate(timeout=5)
