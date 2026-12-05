#!/usr/bin/env python3
"""Exercise the local Mechvibes import converter without touching user data."""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import tracemalloc
import unittest
import wave
import zipfile
import zlib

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


CENTRAL = struct.Struct("<4sHHHHHHIIIHHHHHII")
LOCAL = struct.Struct("<4sHHHHHIIIHH")
END = struct.Struct("<4sHHHHIIH")


def raw_entry(name, data=b"", method=0, declared_size=None, crc=None):
    if isinstance(name, str):
        name = name.encode()
    return (name, data, method,
            len(data) if declared_size is None else declared_size,
            zlib.crc32(data) if crc is None else crc)


def raw_zip(path, entries, declared=None, zip64=False, directory_size=None, prefix=b""):
    """Build a ZIP with attacker-controlled counts, sizes, and methods."""
    locals_ = bytearray()
    centrals = bytearray()
    for name, data, method, declared_size, crc in entries:
        centrals += CENTRAL.pack(b"PK\x01\x02", 20, 20, 0, method, 0, 0, crc,
                                  len(data), declared_size, len(name), 0, 0, 0, 0, 0,
                                  len(locals_)) + name
        locals_ += LOCAL.pack(b"PK\x03\x04", 20, 0, method, 0, 0, crc,
                               len(data), declared_size, len(name), 0) + name + data
    size = len(centrals) if directory_size is None else directory_size
    total = len(entries) if declared is None else declared
    if zip64:
        tail = struct.Struct("<4sQHHIIQQQQ").pack(
            b"PK\x06\x06", 44, 45, 45, 0, 0, total, total, size, len(locals_))
        tail += struct.Struct("<4sIQI").pack(
            b"PK\x06\x07", 0, len(locals_) + len(centrals), 1)
        tail += END.pack(b"PK\x05\x06", 0, 0, 0xFFFF, 0xFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0)
    else:
        tail = END.pack(b"PK\x05\x06", 0, 0, total, total, size, len(locals_), 0)
    path.write_bytes(prefix + bytes(locals_) + bytes(centrals) + tail)
    return path


def module_available(name):
    try:
        return importlib.util.find_spec(name) is not None
    except (ImportError, ValueError):
        return False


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

    def extract(self, archive):
        output = Path(tempfile.mkdtemp(prefix="unpacked-", dir=self.root))
        return IMPORT.unpack(archive, output), output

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

    def test_zip_directory_entry_count_boundaries(self):
        limit = IMPORT.MAX_ENTRIES
        cases = [
            ("at limit", [raw_entry(f"f{i}") for i in range(limit)], {}, "exactly one config"),
            ("over limit", [raw_entry(f"f{i}") for i in range(limit + 1)], {}, "Too many ZIP entries"),
            ("zip64 over limit", [raw_entry(f"f{i}") for i in range(limit + 1)],
             {"zip64": True}, "Too many ZIP entries"),
            ("lying count", [raw_entry(f"f{i}") for i in range(limit * 5)],
             {"declared": 1}, "Too many ZIP entries"),
            ("lying zip64 count", [raw_entry(f"f{i}") for i in range(limit + 5)],
             {"declared": 1, "zip64": True}, "Too many ZIP entries"),
        ]
        for label, entries, options, message in cases:
            with self.subTest(label):
                archive = raw_zip(self.root / "entries.zip", entries, **options)
                with self.assertRaises(ValueError) as caught:
                    self.extract(archive)
                self.assertIn(message, str(caught.exception))
        with self.subTest("directory size over limit"):
            archive = raw_zip(self.root / "wide.zip", [raw_entry("a")],
                              directory_size=IMPORT.MAX_ZIP_DIRECTORY + 1)
            with self.assertRaises(ValueError) as caught:
                self.extract(archive)
            self.assertIn("central directory", str(caught.exception))
        with self.subTest("lying count does not allocate the directory"):
            archive = raw_zip(self.root / "lying.zip",
                              [raw_entry(f"f{i}") for i in range(limit * 20)], declared=1)
            tracemalloc.start()
            try:
                with self.assertRaises(ValueError):
                    self.extract(archive)
                _, peak = tracemalloc.get_traced_memory()
            finally:
                tracemalloc.stop()
            self.assertLess(peak, 8 * 1024 * 1024)

    def test_zip64_and_prepended_packs_still_extract(self):
        entries = [raw_entry("pack/config.json", b"{}"),
                   raw_entry("pack/sound.wav", b"0" * 100)]
        for label, options in [("zip64", {"zip64": True}),
                               ("prepended", {"prefix": b"junk" * 10}),
                               ("prepended zip64", {"prefix": b"junk" * 10, "zip64": True})]:
            with self.subTest(label):
                config, output = self.extract(raw_zip(self.root / "shaped.zip", entries, **options))
                self.assertEqual(config.name, "config.json")
                self.assertEqual((output / "pack" / "sound.wav").read_bytes(), b"0" * 100)

    def test_zip_declared_size_limits(self):
        with self.subTest("per-file limit is inclusive"):
            archive = raw_zip(self.root / "edge.zip", [raw_entry(
                "pack/config.json", b"x" * 10, declared_size=IMPORT.MAX_FILE)])
            config, _ = self.extract(archive)
            self.assertTrue(config.is_file())
        with self.subTest("per-file limit exceeded"):
            archive = raw_zip(self.root / "big.zip", [raw_entry(
                "pack/config.json", b"x" * 10, declared_size=IMPORT.MAX_FILE + 1)])
            with self.assertRaises(ValueError) as caught:
                self.extract(archive)
            self.assertIn("oversized", str(caught.exception))
        with self.subTest("expanded total exceeded by lying sizes"):
            entries = [raw_entry(f"pack/f{i}", b"x" * 10, declared_size=IMPORT.MAX_FILE)
                       for i in range(5)]
            archive = raw_zip(self.root / "total.zip", entries)
            with self.assertRaises(ValueError) as caught:
                self.extract(archive)
            self.assertIn("Expanded ZIP exceeds", str(caught.exception))
        with self.subTest("actual output exceeds declared size"):
            # ZipExtFile caps output at the declared size, so the full-payload
            # CRC no longer matches and extraction fails instead of expanding.
            payload = b"\0" * 100000
            compressor = zlib.compressobj(9, zlib.DEFLATED, -15)
            data = compressor.compress(payload) + compressor.flush()
            archive = raw_zip(self.root / "bomb.zip", [raw_entry(
                "pack/sound.wav", data, method=zipfile.ZIP_DEFLATED,
                declared_size=100, crc=zlib.crc32(payload))])
            with self.assertRaises(zipfile.BadZipFile):
                self.extract(archive)

    def test_zip_compression_methods(self):
        folder = self.pack({
            "config_version": "2", "name": "Methods", "definition_method": "single",
            "audio_file": "sound.wav", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        })
        for label, method in [("stored", zipfile.ZIP_STORED), ("deflated", zipfile.ZIP_DEFLATED)]:
            with self.subTest(label):
                archive = self.root / f"{label}.zip"
                with zipfile.ZipFile(archive, "w", method) as zipped:
                    for name in ("config.json", "sound.wav"):
                        zipped.write(folder / name, f"pack/{name}")
                result, _ = self.convert(archive)
                self.assertTrue(result["ok"])
        rejected = [("bzip2", zipfile.ZIP_BZIP2, "bz2"), ("lzma", zipfile.ZIP_LZMA, "lzma")]
        if hasattr(zipfile, "ZIP_ZSTANDARD"):
            rejected.append(("zstd", zipfile.ZIP_ZSTANDARD, "compression.zstd"))
        for label, method, module in rejected:
            if not module_available(module):
                continue
            with self.subTest(label):
                archive = self.root / f"{label}-rejected.zip"
                with zipfile.ZipFile(archive, "w", method) as zipped:
                    for name in ("config.json", "sound.wav"):
                        zipped.write(folder / name, f"pack/{name}")
                with self.assertRaises(ValueError) as caught:
                    self.convert(archive)
                self.assertIn("compression method", str(caught.exception))
        if module_available("lzma"):
            with self.subTest("lzma second entry"):
                archive = self.root / "mixed.zip"
                with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zipped:
                    zipped.write(folder / "config.json", "pack/config.json")
                    info = zipfile.ZipInfo("pack/sound.wav")
                    info.compress_type = zipfile.ZIP_LZMA
                    zipped.writestr(info, (folder / "sound.wav").read_bytes())
                with self.assertRaises(ValueError) as caught:
                    self.convert(archive)
                self.assertIn("compression method", str(caught.exception))

    def test_zip_pack_with_archive_comment(self):
        folder = self.pack({
            "config_version": "2", "name": "Commented", "definition_method": "single",
            "audio_file": "sound.wav", "definitions": {"KeyA": {"timing": [[0, 100]]}},
        })
        archive = self.root / "commented.zip"
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED) as zipped:
            zipped.comment = b"community pack"
            for name in ("config.json", "sound.wav"):
                zipped.write(folder / name, f"pack/{name}")
        result, _ = self.convert(archive)
        self.assertTrue(result["ok"])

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
