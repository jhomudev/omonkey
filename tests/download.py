#!/usr/bin/env python3
"""Legacy download commands for built-in packs must be offline no-ops."""
import json
import os
from pathlib import Path
import subprocess
import tempfile

binary = str(Path("build/omonkey").resolve())
# Keep the daemon's Unix socket path short even if TMPDIR is long.
with tempfile.TemporaryDirectory(prefix="omonkey-bundled-", dir="/tmp") as tmp:
    env = dict(os.environ, XDG_DATA_HOME=tmp, XDG_RUNTIME_DIR=tmp)
    daemon = subprocess.Popen([binary, "daemon"], env=env, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True)
    try:
        initial = json.loads(daemon.stdout.readline())
        assert initial["ok"] and not initial["enabled"]
        assert len(initial["packs"]) == 10
        legacy = Path(tmp) / "omonkey/sounds/eg-oreo.wav"
        legacy.parent.mkdir(parents=True, exist_ok=True)
        legacy.write_bytes(b"legacy recording")
        for pack in initial["packs"]:
            result = subprocess.run([binary, "download", pack["id"]], env=env,
                                    capture_output=True, text=True, timeout=5)
            state = json.loads(result.stdout)
            assert result.returncode == 0 and state["ok"], state
            assert not state["busy"] and not state["downloading"]
            assert not state["enabled"] and state["keyboards"] == 0
            assert state["selected"] == initial["selected"]
            assert all(row["builtin"] and row["installed"] and row["releaseSounds"]
                       for row in state["packs"])
        assert legacy.read_bytes() == b"legacy recording"
        assert list(legacy.parent.iterdir()) == [legacy]
        print("Bundled download compatibility: 10 packs, no downloads, legacy file preserved")
    finally:
        daemon.terminate()
        daemon.communicate(timeout=5)
