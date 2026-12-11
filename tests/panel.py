#!/usr/bin/env python3
"""Render real lazy popup content in isolation; never contact the installed daemon."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

if json.loads(subprocess.check_output(["hyprctl", "-j", "locked"]))["locked"]:
    raise SystemExit("Unlock the session before rendering the panel.")
output = Path("/tmp/opencode/omonkey-panel")
output.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix="omonkey-panel-", dir="/tmp/opencode") as tmp:
    work = Path(tmp)
    config = work / "config"
    config.mkdir()
    shell = Path(os.environ.get("OMARCHY_PATH", "/usr/share/omarchy")) / "shell"
    for item in shell.iterdir():
        if item.name != "shell.qml":
            (config / item.name).symlink_to(item)
    plugin = work / "plugin"
    plugin.mkdir()
    shutil.copy("Model.js", plugin)
    shutil.copytree("i18n", plugin / "i18n")
    source = Path("Panel.qml").read_text()
    executable = 'Quickshell.env("HOME") + "/.local/bin/omonkey"'
    assert executable in source
    # Only status is requested; /usr/bin/true cannot touch any Omonkey state.
    (plugin / "Panel.qml").write_text(source.replace(executable, '"/usr/bin/true"'))
    template = r'''
import QtQuick
import Quickshell
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons
ShellRoot {
  id: root
  property var widget
  property var popup
  property int step: 0
  PanelWindow {
    id: win
    anchors { top: true; left: true }
    margins { top: 80; left: 80 }
    implicitWidth: 440
    implicitHeight: 900
    exclusionMode: ExclusionMode.Ignore
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None
    color: Commons.Color.popups.background
    Item { id: host; width: 400; height: 30 }
    Rectangle {
      id: frame
      x: 20; y: 20; width: 400; height: 800
      color: Commons.Color.popups.background
    }
  }
  Timer {
    interval: 400; running: true; repeat: true
    onTriggered: {
      if (root.step === 0) {
        var component = Qt.createComponent(PLUGIN_URL)
        if (component.status !== Component.Ready) throw new Error(component.errorString())
        root.widget = component.createObject(host, { moduleName: "isolated-test", height: 30 })
      } else if (root.step === 1) {
        for (var child of root.widget.data)
          if (typeof child.ensureContent === "function") root.popup = child
        if (!root.popup) throw new Error("Lazy panel not found")
        root.popup.ensureContent()
      } else if (root.step === 2) {
        root.widget.daemonState = {
          enabled: false, ready: false, paused: false, busy: false, volume: 55,
          selected: "eg-oreo", keyboardSelection: "all",
          keyboardDevices: [{id: "by-id/example-event-kbd", name: "Example keyboard"}],
          packs: [
            {id: "eg-oreo", name: "EG Oreo", installed: true, builtin: true},
            {id: "custom-example", name: "Imported <sound> & keyboard", installed: true, imported: true}
          ]
        }
        root.widget.connected = true
        root.widget.failure = ""
        var content = root.popup.loadedContent
        if (!content) throw new Error("Lazy content did not load")
        content.parent = frame
        content.width = frame.width
      } else if (root.step === 3 || root.step === 5 || root.step === 7) {
        if (root.step === 5) {
          root.widget.libraryOpen = true
          root.widget.editPack("custom-example")
        }
        if (root.step === 7) root.widget.confirmRemoval = true
        frame.height = root.popup.loadedContent.implicitHeight
        win.implicitHeight = frame.height + 40
      } else if (root.step === 4 || root.step === 6 || root.step === 8) {
        var name = root.step === 4 ? "playback" : root.step === 6 ? "library" : "confirm"
        frame.grabToImage(function(result) {
          result.saveToFile(OUTPUT + "/" + name + ".png")
        })
      } else if (root.step === 9) {
        console.log("PANEL_RENDER_OK")
        Qt.quit()
      }
      root.step++
    }
  }
}
'''
    template = template.replace("PLUGIN_URL", json.dumps((plugin / "Panel.qml").as_uri()))
    template = template.replace("OUTPUT", json.dumps(str(output)))
    (config / "shell.qml").write_text(template)
    env = dict(os.environ, QT_QPA_PLATFORMTHEME="", QT_STYLE_OVERRIDE="")
    result = subprocess.run(["quickshell", "-p", str(config), "--no-color"],
                            env=env, capture_output=True, text=True, timeout=15)
    log = result.stdout + result.stderr
    assert "PANEL_RENDER_OK" in log, log
    problems = [line for line in log.splitlines()
                if ("WARN" in line or "ERROR" in line) and (str(plugin) in line or "shell.qml" in line)]
    assert not problems, "\n".join(problems)
    for name in ("playback", "library", "confirm"):
        assert (output / f"{name}.png").is_file()
    print(f"Isolated lazy panel rendered without plugin QML errors: {output}")
