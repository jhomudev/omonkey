#!/usr/bin/env python3
"""Exercise the local Mechvibes import converter without touching user data."""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import wave
import zipfile

SPEC = importlib.util.spec_from_file_location("import_pack", Path("tools/import-pack.py"))
IMPORT = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(IMPORT)

# The converter receives the same physical Web-code table the daemon uses.
WEB = {
    "KeyA": 30, "KeyS": 31, "Space": 57, "Enter": 28, "Escape": 1,
    "ArrowUp": 103, "ArrowLeft": 105, "Home": 102, "Delete": 111,
    "PrintScreen": 99, "Numpad1": 79, "NumpadEnter": 96, "ControlRight": 97,
}


def write_wav(path, frames=48000, value=1200):
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        wav.writeframes(value.to_bytes(2, "little", signed=True) * frames)


def stage(root):
    path = root / "stage"
    path.mkdir()
    return path


class ImportTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="omonkey-import-", dir="/tmp/opencode")
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def pack(self, config, audio=True):
        folder = Path(tempfile.mkdtemp(prefix="pack-", dir=self.root))
        (folder / "config.json").write_text(json.dumps(config))
        if audio:
            write_wav(folder / "sound.wav")
        return folder

    def convert(self, source):
        output = Path(tempfile.mkdtemp(prefix="stage-", dir=self.root))
        result = IMPORT.run(str(source), str(output), WEB)
        return {"ok": True, **result}, output

    def test_v2_single_press_and_release(self):
        folder = self.pack({
            "config_version": "2", "name": "V2 Single", "definition_method": "single",
            "audio_file": "sound.wav",
            "definitions": {"KeyA": {"timing": [[0, 100], [100, 200]]},
                            "Space": {"timing": [[200, 300]]},
                            "Unknown": {"timing": [[0, 1]]}},
        })
        result, output = self.convert(folder)
        self.assertTrue(result["ok"])
        self.assertEqual(result["skippedKeys"], 1)
        keys = json.loads((output / "keys.json").read_text())
        self.assertEqual(keys["30"], [0, 4800, 4800, 4800])
        self.assertEqual(keys["57"], [9600, 4800])
        self.assertTrue((output / "sound.wav").exists())
        self.assertTrue((output / "pack.json").exists())
        self.assertTrue(result["id"].startswith("custom-"))

    def test_v2_multi_uses_each_key_file(self):
        folder = self.root / "multi"
        folder.mkdir()
        write_wav(folder / "a.wav", 4800, 1000)
        write_wav(folder / "space.wav", 4800, 2000)
        (folder / "config.json").write_text(json.dumps({
            "config_version": "2", "name": "V2 Multi", "definition_method": "multi",
            "definitions": {"KeyA": {"audio_file": "a.wav"},
                            "Space": {"audio_file": "space.wav"}},
        }))
        result, output = self.convert(folder)
        self.assertTrue(result["ok"])
        keys = json.loads((output / "keys.json").read_text())
        self.assertEqual(len(keys["30"]), 2)
        self.assertEqual(len(keys["57"]), 2)
        self.assertNotEqual(keys["30"][0], keys["57"][0])

    def test_v2_defs_array_layout(self):
        folder = self.pack({
            "config_version": 2, "name": "Defs Layout", "audio_file": "sound.wav",
            "defs": {"KeyA": [[0, 100]], "Space": [[100, 200]]},
        })
        result, output = self.convert(folder)
        self.assertTrue(result["ok"])
        keys = json.loads((output / "keys.json").read_text())
        self.assertEqual(keys["30"], [0, 4800])
        self.assertEqual(keys["57"], [4800, 4800])

    def test_classic_single_duration_semantics(self):
        folder = self.pack({
            "name": "Classic Single", "key_define_type": "single", "sound": "sound.wav",
            "defines": {"30": [0, 100], "57": [200, 100]},
        })
        result, output = self.convert(folder)
        self.assertTrue(result["ok"])
        keys = json.loads((output / "keys.json").read_text())
        self.assertEqual(keys["30"], [0, 4800])
        # Offsets point into the combined bank, not the source recording.
        self.assertEqual(keys["57"], [4800, 4800])

    def test_classic_multi_and_extended_codes(self):
        folder = self.root / "classic-multi"
        folder.mkdir()
        write_wav(folder / "a.wav", 4800, 1000)
        write_wav(folder / "up.wav", 4800, 2000)
        (folder / "config.json").write_text(json.dumps({
            "name": "Classic Multi", "key_define_type": "multi",
            "defines": {"30": "a.wav", "57416": "up.wav"},
        }))
        result, output = self.convert(folder)
        self.assertTrue(result["ok"])
        keys = json.loads((output / "keys.json").read_text())
        self.assertEqual(len(keys["30"]), 2)
        self.assertEqual(len(keys["103"]), 2)

    def test_zip_pack(self):
        folder = self.pack({
            "config_version": "2", "name": "Zipped", "definition_method": "single",
            "audio_file": "sound.wav", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        })
        archive = self.root / "pack.zip"
        with zipfile.ZipFile(archive, "w") as zipped:
            for name in ("config.json", "sound.wav"):
                zipped.write(folder / name, f"pack/{name}")
        result, output = self.convert(archive)
        self.assertTrue(result["ok"])
        self.assertEqual(result["name"], "Zipped")
        self.assertTrue((output / "sound.wav").exists())

    def test_rejects_escaping_and_unsafe_inputs(self):
        cases = []
        cases.append(("traversal audio", self.pack({
            "config_version": "2", "name": "Bad", "definition_method": "single",
            "audio_file": "../outside.wav", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        }, audio=False)))
        cases.append(("absolute audio", self.pack({
            "config_version": "2", "name": "Bad", "definition_method": "single",
            "audio_file": "/etc/passwd", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        }, audio=False)))
        cases.append(("no supported keys", self.pack({
            "config_version": "2", "name": "Bad", "definition_method": "single",
            "audio_file": "sound.wav", "definitions": {"Unknown": {"timing": [[0, 100]]}},
        })))
        cases.append(("long clip", self.pack({
            "config_version": "2", "name": "Bad", "definition_method": "single",
            "audio_file": "sound.wav", "definitions": {"KeyA": {"timing": [[0, 1001]]}},
        })))
        empty = self.root / "empty"
        empty.mkdir()
        cases.append(("missing config", empty))
        for label, folder in cases:
            with self.subTest(label):
                with self.assertRaises(ValueError):
                    self.convert(folder)

    def test_rejects_symlink_audio(self):
        folder = self.pack({
            "config_version": "2", "name": "Link", "definition_method": "single",
            "audio_file": "link.wav", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        }, audio=False)
        outside = self.root / "outside.wav"
        write_wav(outside)
        os.symlink(outside, folder / "link.wav")
        with self.assertRaises(ValueError):
            self.convert(folder)

    def test_rejects_duplicate_json_and_oversized_config(self):
        folder = self.root / "duplicate"
        folder.mkdir()
        write_wav(folder / "sound.wav")
        (folder / "config.json").write_text(
            '{"config_version":"2","name":"A","name":"B","definition_method":"single",'
            '"audio_file":"sound.wav","definitions":{"KeyA":{"timing":[[0,100]]}}}')
        with self.assertRaises(ValueError):
            self.convert(folder)
        folder = self.root / "oversized"
        folder.mkdir()
        (folder / "config.json").write_text("x" * (IMPORT.MAX_CONFIG + 1))
        with self.assertRaises(ValueError):
            self.convert(folder)

    def test_rejects_zip_traversal_and_duplicate_configs(self):
        traversal = self.root / "traversal.zip"
        with zipfile.ZipFile(traversal, "w") as zipped:
            zipped.writestr("../evil", b"x")
            zipped.writestr("pack/config.json", "{}")
        with self.assertRaises(ValueError):
            self.convert(traversal)
        duplicate = self.root / "duplicate.zip"
        with zipfile.ZipFile(duplicate, "w") as zipped:
            zipped.writestr("a/config.json", "{}")
            zipped.writestr("b/config.json", "{}")
        with self.assertRaises(ValueError):
            self.convert(duplicate)

    def test_cli_contract_returns_json(self):
        folder = self.pack({
            "config_version": "2", "name": "Contract", "definition_method": "single",
            "audio_file": "sound.wav", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        })
        output = stage(self.root)
        result = subprocess.run(
            [sys.executable, "tools/import-pack.py", str(folder), str(output),
             json.dumps(WEB), str(os.getpid())],
            capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr)
        payload = json.loads(result.stdout.strip().splitlines()[-1])
        self.assertTrue(payload["ok"])
        self.assertTrue(payload["id"].startswith("custom-"))


if __name__ == "__main__":
    if not shutil.which("ffmpeg"):
        print("Import tests skipped: ffmpeg is not installed")
        raise SystemExit(0)
    unittest.main(verbosity=2)
