#!/usr/bin/env python3
"""Verify bundled recordings against pinned sources and their prepared PCM."""
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
import wave

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("prepare", ROOT / "tools/prepare-sounds.py")
prepare = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(prepare)


class BundledTests(unittest.TestCase):
    def test_source_hashes_and_original_pcm(self):
        catalog = json.loads((ROOT / "src/catalog.json").read_text())
        self.assertEqual(len(catalog), 10)
        self.assertEqual(len({pack["id"] for pack in catalog}), 10)
        for pack in catalog:
            with self.subTest(pack=pack["id"]):
                source = ROOT / "assets/mechvibes" / pack["id"]
                prepare.verified(source / "config.json", pack["configSha256"], 65536)
                prepare.verified(source / pack["file"], pack["sha256"], 4 * 1024 * 1024)
                original = subprocess.run(
                    ["ffmpeg", "-nostdin", "-v", "error", "-i", str(source / pack["file"]),
                     "-ac", "1", "-ar", "48000", "-f", "s16le", "-"],
                    capture_output=True, check=True, timeout=30,
                ).stdout
                with wave.open(str(ROOT / "build/sounds" / (pack["id"] + ".wav"))) as wav:
                    self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()),
                                     (1, 2, 48000))
                    self.assertEqual(wav.readframes(wav.getnframes()), original)

    def test_verified_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "sound.ogg"
            path.write_bytes(b"original")
            digest = hashlib.sha256(b"original").hexdigest()
            self.assertEqual(prepare.verified(path, digest, 8), b"original")

    def test_rejects_changed_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "sound.ogg"
            path.write_bytes(b"changed")
            with self.assertRaises(ValueError):
                prepare.verified(path, hashlib.sha256(b"original").hexdigest(), 8)

    def test_rejects_oversized_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "sound.ogg"
            path.write_bytes(b"original")
            with self.assertRaises(ValueError):
                prepare.verified(path, hashlib.sha256(b"original").hexdigest(), 7)


unittest.main()
