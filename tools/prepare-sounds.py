#!/usr/bin/env python3
"""Verify vendored Mechvibes recordings and prepare offline 48 kHz PCM resources."""
import hashlib
import json
from pathlib import Path
import subprocess
import wave


def verified(path, digest, limit):
    with path.open("rb") as source:
        data = source.read(limit + 1)
    if len(data) > limit or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"Bundled sound failed size/checksum verification: {path}")
    return data


def prepare(root):
    output = root / "build" / "sounds"
    output.mkdir(parents=True, exist_ok=True)
    catalog = json.loads((root / "src" / "catalog.json").read_text())
    for pack in catalog:
        source = root / "assets" / "mechvibes" / pack["id"]
        verified(source / "config.json", pack["configSha256"], 65536)
        verified(source / pack["file"], pack["sha256"], 4 * 1024 * 1024)
        pcm = subprocess.run(
            ["ffmpeg", "-nostdin", "-v", "error", "-i", str(source / pack["file"]),
             "-t", "120.001", "-ac", "1", "-ar", "48000", "-f", "s16le", "-"],
            capture_output=True, check=True, timeout=30,
        ).stdout
        if not pcm or len(pcm) % 2 or len(pcm) > 120 * 48000 * 2:
            raise ValueError(f"Bundled sound has invalid PCM length: {pack['id']}")
        temporary = output / (pack["id"] + ".wav.tmp")
        with wave.open(str(temporary), "wb") as wav:
            wav.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
            wav.writeframes(pcm)
        temporary.replace(output / (pack["id"] + ".wav"))


if __name__ == "__main__":
    prepare(Path(__file__).resolve().parents[1])
