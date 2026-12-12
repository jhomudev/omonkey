#!/usr/bin/env python3
"""Regression checks for the Panel.qml lint fixes.

The plugin-owned defects (a QQuickItem `state` shadow, an unqualified
ShellIpc alias, block-scope loop vars, and delegate `modelData` access)
must stay fixed. The 28 remaining `missing-property` warnings are known
static-typing limits of the installed Omarchy shell: `Commons.Color.popups`,
`Style.font`, and `Style.spacing` are typed as generic QtObject, and
`panel.loadedContent` members target the lazily loaded content
item. They are counted exactly so an upstream change forces re-evaluation
instead of silently drifting. See docs/QML-WARNINGS.md.
"""
import json
import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path

panel = Path("Panel.qml").read_text()
library = Path("Library.qml").read_text()
manifest = json.loads(Path("manifest.json").read_text())

assert manifest["id"] == "local.omonkey"
assert manifest["version"] == "0.2.0"

# The daemon snapshot used to be `property var state`, shadowing
# QQuickItem.state; every reference must use the renamed property.
assert not re.search(r"^\s*property\s+\w+\s+state\b", panel, re.M), "state property shadow returned"
assert "property var daemonState:" in panel
assert not re.search(r"\broot\.state\b", panel)
assert not re.search(r"(?<![\w.])state\.", panel), "bare state reference remains"
assert "root.daemonState = parsed" in panel
assert "Object.assign({}, daemonState" in panel

assert panel.startswith("pragma ComponentBehavior: Bound\n")
assert "Commons.ShellIpc {" in panel
assert not re.search(r"^\s*ShellIpc\s*\{", panel, re.M)
assert "for (let row = 0" in panel and "for (let col = 0" in panel
assert "for (var " not in panel

# The Repeater delegate declares modelData as required; its children must
# qualify it through the delegate root instead of the outer context.
assert "id: packRow" in library
assert "required property var modelData" in library
assert "packRow.modelData." in library
# Delegate-root references may be unqualified; nested children must qualify them.
assert "view.controller.run([\"select\", packRow.modelData.id])" in library
assert "maximumLength: 80" in library
assert "textFormat: Text.PlainText" in Path("OmonkeyText.qml").read_text()

# Prefer Qt's qmllint: a bare `qmllint` on PATH may be an unrelated tool.
qmllint = next(
    (p for p in ("/usr/lib/qt6/bin/qmllint", shutil.which("qmllint")) if p and os.path.exists(p)),
    None,
)
shell = Path(os.environ.get("OMARCHY_PATH", "/usr/share/omarchy")) / "shell"
if qmllint and shell.is_dir():
    # qs imports resolve only through a physical import root whose `qs`
    # entry points at the installed shell; pointing -I at the shell dir
    # itself leaves the virtual qs namespace unresolved.
    with tempfile.TemporaryDirectory(prefix="omonkey-lint-") as tmp:
        Path(tmp, "qs").symlink_to(shell, target_is_directory=True)
        result = subprocess.run(
            [qmllint, "-I", tmp, "Panel.qml", "Playback.qml", "Library.qml", "Settings.qml", "OmonkeyText.qml", "OmonkeyButton.qml"],
            capture_output=True, text=True, timeout=120,
        )
    output = result.stdout + result.stderr
    warnings = [line for line in output.splitlines() if line.startswith("Warning:")]
    categories = set(re.findall(r"\[([a-z-]+)\]", output))
    assert categories <= {"missing-property"}, f"unexpected lint categories: {sorted(categories)}"
    assert len(warnings) == 28, f"expected 28 documented missing-property warnings, got {len(warnings)}"
    print("QML warnings: source assertions passed; lint residual is 28 missing-property (26 generic-object tokens, 2 loadedContent)")
else:
    print("QML warnings: source assertions passed; qmllint lint check skipped (tool or Omarchy shell not found)")
