#!/usr/bin/env python3
"""Convert an untrusted local Mechvibes pack into an isolated PCM bank.

Runs only on explicit import, in a separate process; never on a keystroke.
"""
import ctypes
import hashlib
import json
import math
import os
from pathlib import Path, PurePosixPath
import shutil
import signal
import stat
import subprocess
import sys
import unicodedata
import wave
import zipfile

MAX_CONFIG = 65536
MAX_FILE = 32 * 1024 * 1024
MAX_ARCHIVE = 64 * 1024 * 1024
MAX_TOTAL = 128 * 1024 * 1024
MAX_PCM = 16 * 1024 * 1024
MAX_BANK = 120 * 48000 * 2
FORMATS = {".wav": "wav", ".ogg": "ogg", ".mp3": "mp3", ".flac": "flac"}


def die_with_parent(parent):
    # Imports and their ffmpeg child must not outlive a killed/restarted daemon.
    if ctypes.CDLL(None, use_errno=True).prctl(1, signal.SIGKILL, 0, 0, 0) != 0:
        raise OSError("Cannot set import worker lifetime")
    if os.getppid() != parent:
        os.kill(os.getpid(), signal.SIGKILL)


def unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("Duplicate JSON key")
        result[key] = value
    return result


def read_json(path):
    if path.stat().st_size > MAX_CONFIG:
        raise ValueError("Pack configuration exceeds 64 KiB")
    def invalid(_):
        raise ValueError("Non-finite JSON number")
    result = json.loads(path.read_text(encoding="utf-8-sig"),
                        object_pairs_hook=unique_object, parse_constant=invalid)
    if not isinstance(result, dict):
        raise ValueError("Pack configuration must be a JSON object")
    return result


def safe_relative(name):
    if not isinstance(name, str) or not name or len(name) > 512:
        raise ValueError("Invalid pack file path")
    # Windows-authored packs may use backslashes; on Linux they are literal
    # filename bytes, so normalise them to the pack-relative separator.
    path = PurePosixPath(name.replace("\\", "/"))
    if path.is_absolute() or ".." in path.parts or not path.parts or len(path.parts) > 16:
        raise ValueError("Pack file escapes its folder")
    if any(":" in part or any(ord(c) < 32 for c in part) for part in path.parts):
        raise ValueError("Invalid pack file path")
    return path


def asset(root, name):
    relative = safe_relative(name)
    path = root.joinpath(*relative.parts)
    for parent in (path, *path.parents):
        if parent == root:
            break
        if parent.is_symlink():
            raise ValueError("Symbolic links are not allowed in packs")
    resolved = path.resolve(strict=True)
    if not resolved.is_relative_to(root) or not resolved.is_file():
        raise ValueError("Pack audio must be a regular file inside its folder")
    if resolved.suffix.lower() not in FORMATS or resolved.stat().st_size > MAX_FILE:
        raise ValueError("Expected WAV, OGG, MP3 or FLAC audio no larger than 32 MiB")
    return resolved


def unpack(source, destination):
    if source.stat().st_size > MAX_ARCHIVE:
        raise ValueError("ZIP exceeds 64 MiB")
    total = 0
    seen = set()
    with zipfile.ZipFile(source) as archive:
        entries = archive.infolist()
        if len(entries) > 1024:
            raise ValueError("Too many ZIP entries")
        for entry in entries:
            relative = safe_relative(entry.filename)
            if relative.parts[0] == "__MACOSX" or relative.name == ".DS_Store":
                continue
            name = str(relative)
            kind = stat.S_IFMT(entry.external_attr >> 16)
            if name in seen or entry.flag_bits & 1:
                raise ValueError("Duplicate paths or encrypted ZIP entries are not allowed")
            seen.add(name)
            if kind not in (0, stat.S_IFREG, stat.S_IFDIR):
                raise ValueError("ZIP links and special files are not allowed")
            if entry.is_dir():
                destination.joinpath(*relative.parts).mkdir(parents=True, exist_ok=True)
                continue
            if kind == stat.S_IFDIR or entry.file_size > MAX_FILE:
                raise ValueError("Invalid or oversized ZIP entry")
            total += entry.file_size
            if total > MAX_TOTAL:
                raise ValueError("Expanded ZIP exceeds 128 MiB")
            target = destination.joinpath(*relative.parts)
            target.parent.mkdir(parents=True, exist_ok=True)
            count = 0
            with archive.open(entry) as src, target.open("xb") as out:
                while chunk := src.read(65536):
                    count += len(chunk)
                    if count > entry.file_size or count > MAX_FILE:
                        raise ValueError("ZIP entry exceeds its declared size")
                    out.write(chunk)
        configs = [p for p in destination.rglob("*") if p.name.lower() == "config.json" and p.is_file()]
        if len(configs) != 1:
            raise ValueError("ZIP must contain exactly one config.json")
        return configs[0]


def legacy_codes(web):
    # Classic Mechvibes uses IOHook's XT codes, not X11 keycodes or typed characters.
    result = {str(code): code for code in (*range(1, 84), 86, 87, 88)}
    extended = {
        0x1C: "NumpadEnter", 0x1D: "ControlRight", 0x35: "NumpadDivide",
        0x37: "PrintScreen", 0x38: "AltRight", 0x45: "Pause",
        0x47: "Home", 0x48: "ArrowUp", 0x49: "PageUp", 0x4B: "ArrowLeft",
        0x4D: "ArrowRight", 0x4F: "End", 0x50: "ArrowDown", 0x51: "PageDown",
        0x52: "Insert", 0x53: "Delete", 0x5B: "MetaLeft", 0x5C: "MetaRight",
        0x5D: "ContextMenu",
    }
    for scan, name in extended.items():
        if name in web:
            for prefix in (0x0E00, 0xE000):
                result[str(prefix | scan)] = web[name]
    for code in (71, 72, 73, 75, 76, 77, 79, 80, 81, 82, 83):
        result[str(0xEE00 | code)] = code
    return result


def timing(pair, duration=False):
    if not isinstance(pair, list) or len(pair) < 2:
        raise ValueError("Expected a timing pair")
    if any(type(x) not in (int, float) or not math.isfinite(x) for x in pair[:2]):
        raise ValueError("Invalid timing number")
    start, end = pair[0], pair[1]
    if duration:
        end += start
    if start < 0 or end <= start or end > 120000 or end - start > 1000:
        raise ValueError("Key segments must be positive, at most one second, within 120 seconds")
    begin = math.floor(start * 48 + 0.5)
    finish = math.floor(end * 48 + 0.5)
    if finish <= begin:
        raise ValueError("Empty audio segment")
    return begin, finish


def first_audio(root):
    for path in sorted(root.iterdir()):
        if path.is_file() and not path.is_symlink() and path.suffix.lower() in FORMATS:
            return path.name
    return None


def definitions(config, web, root):
    """Return evdev -> [(relative audio file, optional frame range), ...]."""
    modern = config.get("definitions", config.get("defs"))
    classic = config.get("defines")
    output = {}
    skipped = 0
    audio = config.get("audio_file") or config.get("source") or config.get("sound")
    if modern is not None:
        if str(config.get("config_version", "2")) not in ("2", "2.0"):
            raise ValueError("Unsupported Mechvibes configuration version")
        if not isinstance(modern, dict) or not 1 <= len(modern) <= 255:
            raise ValueError("Invalid definitions")
        method = config.get("definition_method", "single")
        if method not in ("single", "multi"):
            raise ValueError("Unsupported definition method")
        for name, entry in modern.items():
            if name not in web:
                skipped += 1
                continue
            if isinstance(entry, dict):
                clip_audio = audio if method == "single" else (entry.get("audio_file") or audio)
                pairs = entry.get("timing")
            elif isinstance(entry, list):
                # The alternate "defs" layout maps a key directly to timing pairs.
                clip_audio = audio
                pairs = entry
            else:
                raise ValueError("Invalid key definition")
            if not clip_audio:
                raise ValueError("This pack does not name its audio file")
            if pairs is None:
                clips = [(clip_audio, None)]
            else:
                if not isinstance(pairs, list) or not 1 <= len(pairs) <= 2:
                    raise ValueError("Expected one press and optional release segment per key")
                clips = [(clip_audio, timing(pair)) for pair in pairs]
            output[web[name]] = clips
    elif isinstance(classic, dict) and 1 <= len(classic) <= 512:
        codes = legacy_codes(web)
        method = config.get("key_define_type", config.get("method", "single"))
        if method not in ("single", "multi"):
            raise ValueError("Unsupported classic definition method")
        if method == "single" and not audio:
            audio = first_audio(root)
        if method == "single" and not audio:
            raise ValueError("This pack does not name its audio file")
        phases = {}
        for name, entry in classic.items():
            release = name.endswith("-up")
            code = name[:-3] if release else name
            if code not in codes:
                skipped += 1
                continue
            clip = (audio, timing(entry, duration=True)) if method == "single" else (entry, None)
            phases.setdefault(codes[code], {})[int(release)] = clip
        for code, pair in phases.items():
            if 0 in pair:
                output[code] = [pair[0]] + ([pair[1]] if 1 in pair else [])
    else:
        raise ValueError("No supported Mechvibes definitions found")
    if not output:
        raise ValueError("This pack has no supported keyboard keys")
    return output, skipped


def display_name(value):
    if not isinstance(value, str):
        raise ValueError("Pack name must be text")
    value = unicodedata.normalize("NFC", value).strip()
    if not 1 <= len(value) <= 80 or any(unicodedata.category(c).startswith("C") for c in value):
        raise ValueError("Pack name must contain 1–80 visible characters")
    return value


def run(source, stage, web):
    source = Path(source).resolve(strict=True)
    stage = Path(stage).resolve(strict=True)
    if not stage.is_dir() or any(stage.iterdir()):
        raise ValueError("Import staging folder must be empty")
    work = stage / "work"
    work.mkdir()
    if source.is_dir():
        config_path = source / "config.json"
    elif source.suffix.lower() == ".zip":
        config_path = unpack(source, work / "unpacked")
    elif source.name.lower() == "config.json":
        config_path = source
    else:
        raise ValueError("Select a ZIP, a pack folder, or its config.json")
    if config_path.is_symlink() or not config_path.is_file():
        raise ValueError("Missing regular config.json")
    config = read_json(config_path)
    root = config_path.parent.resolve()
    name = display_name(config.get("name", config_path.parent.name))
    clips, skipped = definitions(config, web, root)
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise ValueError("ffmpeg is required to import packs")
    cache = {}
    decoded_total = source_total = 0
    identity = hashlib.sha256(json.dumps(config, sort_keys=True, ensure_ascii=False).encode())
    bank = bytearray()
    mapping = {}
    used = {}
    for code, phases in sorted(clips.items()):
        segments = []
        for filename, bounds in phases:
            original = asset(root, filename)
            if original not in cache:
                source_total += original.stat().st_size
                if len(cache) >= 256 or source_total > MAX_TOTAL:
                    raise ValueError("Too much source audio")
                data = original.read_bytes()
                if len(data) > MAX_FILE:
                    raise ValueError("Audio file grew beyond its limit")
                identity.update(hashlib.sha256(data).digest())
                copied = work / f"source-{len(cache)}{original.suffix.lower()}"
                copied.write_bytes(data)
                converted = work / f"pcm-{len(cache)}.wav"
                parent = os.getpid()
                try:
                    subprocess.run([ffmpeg, "-nostdin", "-v", "error", "-y",
                        "-protocol_whitelist", "file", "-threads", "1", "-filter_threads", "1",
                        "-f", FORMATS[original.suffix.lower()], "-i", str(copied),
                        "-t", "120", "-vn", "-sn", "-dn", "-ac", "1", "-ar", "48000",
                        "-c:a", "pcm_s16le", str(converted)],
                        stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                        timeout=15, check=True, preexec_fn=lambda: die_with_parent(parent))
                except (subprocess.SubprocessError, OSError) as error:
                    raise ValueError("Cannot decode pack audio; check the files and ffmpeg installation") from error
                if converted.stat().st_size > MAX_PCM:
                    raise ValueError("Decoded audio is too large")
                with wave.open(str(converted)) as wav:
                    if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, 48000):
                        raise ValueError("Invalid converted audio")
                    pcm = wav.readframes(wav.getnframes())
                decoded_total += len(pcm)
                if decoded_total > 64 * 1024 * 1024:
                    raise ValueError("Too much decoded audio")
                cache[original] = pcm
            pcm = cache[original]
            begin, end = bounds if bounds is not None else (0, len(pcm) // 2)
            if begin < 0 or end <= begin or end > len(pcm) // 2 or end - begin > 48000:
                raise ValueError("Key timing exceeds its audio, or a key clip is longer than one second")
            clip_id = (original, begin, end)
            if clip_id not in used:
                used[clip_id] = len(bank) // 2
                bank.extend(pcm[begin * 2:end * 2])
                if len(bank) > MAX_BANK:
                    raise ValueError("Combined keyboard audio exceeds 120 seconds")
            segments.extend((used[clip_id], end - begin))
        mapping[str(code)] = segments
    if not mapping or len(mapping) > 255:
        raise ValueError("This pack has no usable keyboard keys or too many")
    pack_id = "custom-" + identity.hexdigest()[:24]
    with wave.open(str(stage / "sound.wav"), "wb") as wav:
        wav.setparams((1, 2, 48000, 0, "NONE", "not compressed"))
        wav.writeframes(bank)
    (stage / "keys.json").write_text(json.dumps(mapping, separators=(",", ":")))
    metadata = {"id": pack_id, "name": name, "imported": True, "skippedKeys": skipped}
    (stage / "pack.json").write_text(json.dumps(metadata, ensure_ascii=False))
    shutil.rmtree(work)
    return metadata


if __name__ == "__main__":
    try:
        die_with_parent(int(sys.argv[4]) if len(sys.argv) > 4 else os.getppid())
        result = run(sys.argv[1], sys.argv[2], json.loads(sys.argv[3]))
        print(json.dumps({"ok": True, **result}, ensure_ascii=False), flush=True)
    except Exception as error:
        print(json.dumps({"ok": False, "error": str(error)[:512]}, ensure_ascii=False), flush=True)
        sys.exit(1)
