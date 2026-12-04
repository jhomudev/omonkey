#!/usr/bin/env python3
"""Install one conflict-checked, reversible Omarchy Lua shortcut."""
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import time

START = "-- >>> Omonkey shortcut\n"
END = "-- <<< Omonkey shortcut\n"
DESCRIPTION = "Toggle Omonkey keyboard sounds"
COMMAND = "omarchy-shell local.omonkey toggleSounds"
CANDIDATES = (
    ("SUPER + CTRL + ALT + K", 76, "k", 45),
    ("SUPER + CTRL + SHIFT + K", 69, "k", 45),
    ("SUPER + CTRL + ALT + M", 76, "m", 58),
    ("SUPER + CTRL + ALT + F12", 76, "f12", 96),
)


def block(chord):
    return START + f'o.bind("{chord}", "{DESCRIPTION}", "{COMMAND}")\n' + END


def existing(text):
    if START not in text and END not in text:
        return None
    if text.count(START) != 1 or text.count(END) != 1:
        raise ValueError("Malformed Omonkey shortcut block; no changes made.")
    start = text.index(START)
    end = text.index(END) + len(END)
    content = text[start:end]
    for candidate in CANDIDATES:
        if content == block(candidate[0]):
            return candidate
    raise ValueError("Modified Omonkey shortcut block; no changes made.")


def matches(binding, candidate):
    _, mask, key, code = candidate
    return binding.get("modmask") == mask and (
        binding.get("catch_all") or binding.get("keycode") == code
        or str(binding.get("key", "")).casefold() in (key, f"code:{code}")
    )


def choose(bindings, owned=None):
    ordered = ([owned] if owned else []) + [item for item in CANDIDATES if item != owned]
    for candidate in ordered:
        conflicts = [binding for binding in bindings if matches(binding, candidate)]
        if owned == candidate:
            for index, binding in enumerate(conflicts):
                if binding.get("description") == DESCRIPTION:
                    conflicts.pop(index)
                    break
        if not conflicts:
            return candidate
    raise ValueError("No unused Omonkey shortcut found. Existing shortcuts were not replaced.")


def updated(text, candidate):
    previous = existing(text)
    if previous:
        return text.replace(block(previous[0]), block(candidate[0]) if candidate else "", 1)
    if not candidate:
        return text
    return text + ("" if not text or text.endswith("\n") else "\n") + "\n" + block(candidate[0])


def hypr(*args):
    return subprocess.check_output(["hyprctl", *args], text=True, timeout=10).strip()


def atomic_write(path, content, mode):
    fd, name = tempfile.mkstemp(prefix=".omonkey-", dir=path.parent)
    try:
        with os.fdopen(fd, "w") as stream:
            stream.write(content)
            stream.flush()
            os.fsync(stream.fileno())
        os.chmod(name, mode)
        os.replace(name, path)
    finally:
        if os.path.exists(name):
            os.unlink(name)


def main(action):
    config = Path(os.environ.get("XDG_CONFIG_HOME", str(Path.home() / ".config")))
    path = (config / "hypr" / "bindings.lua").resolve()
    original = path.read_text()
    owned = existing(original)
    if action == "uninstall" and not owned:
        return
    if hypr("configerrors"):
        raise ValueError("Fix existing Hyprland configuration errors before changing shortcuts.")
    candidate = choose(json.loads(hypr("-j", "binds")), owned) if action == "install" else None
    content = updated(original, candidate)
    mode = stat.S_IMODE(path.stat().st_mode)
    if content != original:
        backup = path.with_name(path.name + f".omonkey-{time.time_ns()}.bak")
        backup.write_bytes(path.read_bytes())
        atomic_write(path, content, mode)
    try:
        hypr("reload")
        errors = hypr("configerrors")
        if errors:
            raise ValueError(errors)
        if candidate:
            bindings = [b for b in json.loads(hypr("-j", "binds")) if matches(b, candidate)]
            if len(bindings) != 1 or bindings[0].get("description") != DESCRIPTION:
                raise ValueError("Shortcut verification failed; restoring original bindings.")
    except Exception:
        if content != original:
            atomic_write(path, original, mode)
            hypr("reload")
        raise
    print(f"Omonkey shortcut: {candidate[0]}" if candidate else "Omonkey shortcut removed.")


if __name__ == "__main__":
    try:
        if len(sys.argv) != 2 or sys.argv[1] not in ("install", "uninstall"):
            raise ValueError("Usage: shortcut.py install|uninstall")
        main(sys.argv[1])
    except (ValueError, OSError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
