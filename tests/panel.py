#!/usr/bin/env python3
"""Render real lazy popup content in isolation; never contact the installed daemon."""
import json
import os
from pathlib import Path
import shutil
import shlex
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
    events = config / "TestEvents"
    events.mkdir()
    shutil.copy("tests/keyevents.cpp", events)
    libexec = subprocess.check_output(
        ["pkg-config", "--variable=libexecdir", "Qt6Core"], text=True).strip()
    flags = shlex.split(subprocess.check_output(
        ["pkg-config", "--cflags", "--libs", "Qt6Quick", "Qt6Qml"], text=True))
    subprocess.run([str(Path(libexec) / "moc"), str(events / "keyevents.cpp"),
                    "-o", str(events / "keyevents.moc"),
                    *[flag for flag in flags if flag.startswith(("-I", "-D"))]], check=True)
    subprocess.run(["c++", "-shared", "-fPIC", str(events / "keyevents.cpp"),
                    "-o", str(events / "libtestevents.so"), *flags], check=True)
    (events / "qmldir").write_text("module TestEvents\nplugin testevents\n")
    shell = Path(os.environ.get("OMARCHY_PATH", "/usr/share/omarchy")) / "shell"
    for item in shell.iterdir():
        if item.name != "shell.qml":
            (config / item.name).symlink_to(item)
    plugin = work / "plugin"
    plugin.mkdir()
    shutil.copy("Model.js", plugin)
    for name in ("Playback.qml", "Library.qml", "Settings.qml", "OmonkeyText.qml", "OmonkeyButton.qml"):
        shutil.copy(name, plugin)
    shutil.copytree("i18n", plugin / "i18n")
    source = Path("Panel.qml").read_text()
    executable = 'Quickshell.env("HOME") + "/.local/bin/omonkey"'
    assert executable in source
    # Isolated delayed commands expose polling/click races without using the daemon.
    fake = work / "fake-omonkey"
    command_log = work / "commands"
    fake.write_text(f'#!/bin/sh\nprintf "%s\\n" "$*" >> "{command_log}"\nsleep 0.12\n')
    fake.chmod(0o700)
    (plugin / "Panel.qml").write_text(source.replace(executable, json.dumps(str(fake))))
    template = r'''
import QtQuick
import Quickshell
import Quickshell.Wayland
import qs.Commons
import qs.Commons as Commons
import TestEvents 1.0
ShellRoot {
  id: root
  property var widget
  property var popup
  property int step: 0
  property int accessiblePresses: 0
  property var disabledProbe: null
  property var hierarchyProbe: null
  property var favoriteProbe: null
  KeyEvents { id: keys }
  function checkRemovalKeys() {
    var remove = findNamed(root.popup.loadedContent, "omonkey-remove")
    if (!remove || !remove.enabled) throw new Error("Removal probe unavailable")
    var activations = 0
    var count = function() { activations++ }
    remove.clicked.connect(count)
    for (var key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]) {
      root.widget.confirmRemoval = false
      var before = activations
      keys.send(remove, key, true)
      if (!root.widget.confirmRemoval || activations !== before + 1)
        throw new Error("Initial key did not arm removal: " + key + "; clicks=" + activations
          + "; armed=" + root.widget.confirmRemoval + "; visible=" + remove.visible)
      for (var i = 0; i < 5; i++) {
        keys.send(remove, key, false, true)
        keys.send(remove, key, true, true)
      }
      if (!root.widget.confirmRemoval || activations !== before + 1 || root.widget.controlsBusy)
        throw new Error("Held key confirmed removal: " + key)
      keys.send(remove, key, false)
      // Keep commands queued behind an isolated fake status poll while testing all keys.
      keys.send(remove, key, true)
      keys.send(remove, key, false)
      if (root.widget.confirmRemoval || activations !== before + 2)
        throw new Error("Fresh press did not confirm removal: " + key)
      if (JSON.stringify(root.widget.pendingCommand) !== '["remove","custom-example"]')
        throw new Error("Fresh confirmation did not queue the fixture removal")
      root.widget.pendingCommand = null
    }
    remove.enabled = false
    var before = activations
    for (var key of [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Space]) {
      keys.send(remove, key, true)
      keys.send(remove, key, false)
    }
    remove.Accessible.pressAction()
    if (activations !== before) throw new Error("Disabled removal activated")
    remove.enabled = true
    remove.focusable = false
    keys.send(remove, Qt.Key_Return, true)
    keys.send(remove, Qt.Key_Return, false)
    if (activations !== before) throw new Error("Non-focusable button activated")
    remove.focusable = true
    remove.Accessible.pressAction()
    if (!root.widget.confirmRemoval || activations !== before + 1)
      throw new Error("Accessible removal did not arm")
    keys.send(remove, Qt.Key_Return, true)
    keys.send(remove, Qt.Key_Return, false)
    remove.clicked.disconnect(count)
    console.log("REMOVAL_KEYS_OK Return Enter Space: initial/repeat/fresh/disabled/accessibility")
  }
  function contrast(a, b) {
    function luminance(c) {
      var channels = [c.r, c.g, c.b].map(function(v) {
        return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4)
      })
      return channels[0] * 0.2126 + channels[1] * 0.7152 + channels[2] * 0.0722
    }
    var x = luminance(a), y = luminance(b)
    return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05)
  }
  function findNamed(item, name) {
    if (item.objectName === name) return item
    for (var child of (item.children || [])) {
      var result = findNamed(child, name)
      if (result) return result
    }
    return null
  }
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
      try {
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
          releaseEnabled: true, releaseSounds: false,
          selected: "eg-oreo", keyboardSelection: "all",
          favorites: FAVORITE_FIXTURE,
          keyboardDevices: [{id: "by-id/example-event-kbd", name: "Example keyboard"}],
          packs: PACK_FIXTURE
        }
        root.widget.connected = true
        root.widget.failure = ""
        var content = root.popup.loadedContent
        if (!content) throw new Error("Lazy content did not load")
        content.parent = frame
        content.width = frame.width
      } else if (root.step === 3 || root.step === 5 || root.step === 7 || root.step === 9 || root.step === 11
                 || root.step === 13 || root.step === 15 || root.step === 17 || root.step === 19) {
        if (root.step === 3) {
          var volume = root.findNamed(root.popup.loadedContent, "omonkey-volume")
          if (!volume || volume.Accessible.description !== "55%")
            throw new Error("Localized volume description missing")
          volume.dragging = true
          volume.liveValue = 42.6
          if (volume.Accessible.description !== "43%") throw new Error("Live volume description did not round")
          volume.dragging = false
          volume.liveValue = volume.value
          root.favoriteProbe = root.findNamed(root.popup.loadedContent, "omonkey-favorite-eg-oreo")
          if (!root.favoriteProbe) throw new Error("Favorite probe missing")
          root.favoriteProbe.hasCursor = true
          root.widget.daemonState = Object.assign({}, root.widget.daemonState, { volume: 56 })
          if (volume.Accessible.description !== "56%") throw new Error("Volume description did not update")
          if (root.findNamed(root.popup.loadedContent, "omonkey-favorite-eg-oreo") !== root.favoriteProbe)
            throw new Error("Status update recreated favorite delegate")
          root.widget.refresh()
          if (root.widget.controlsBusy || !root.favoriteProbe.enabled || root.favoriteProbe.opacity !== 1)
            throw new Error("Status poll disabled or dimmed favorite")
          root.widget.run(["select", "eg-oreo"])
          if (!root.widget.controlsBusy || root.widget.pendingCommand === null)
            throw new Error("Click during status poll was not queued")
          if (root.favoriteProbe.enabled || root.favoriteProbe.opacity !== 1)
            throw new Error("Queued command must block without flashing favorites")
        }
        if (root.step === 5) {
          var library = root.findNamed(root.popup.loadedContent, "omonkey-library")
          if (!library || library.results.length !== 11) throw new Error("Library model missing")
          root.widget.searchQuery = "IMPORTED"
          if (library.results.length !== 1) throw new Error("Case-insensitive search failed")
          var clear = root.findNamed(library, "omonkey-clear-search")
          if (!clear || clear.Accessible.role !== Accessible.Button) throw new Error("Search button is not accessible")
          clear.Accessible.pressAction()
          if (root.widget.searchQuery !== "") throw new Error("Clear-search action failed")
          root.widget.favoritesOnly = true
          if (library.results.length !== 4) throw new Error("Favorite filter failed")
          root.widget.favoritesOnly = false
          var snapshot = root.widget.librarySnapshot
          root.widget.daemonState = Object.assign({}, root.widget.daemonState, { previewReady: true })
          if (root.widget.librarySnapshot !== snapshot) throw new Error("Status poll changed library snapshot")
          var buttonComponent = Qt.createComponent(BUTTON_URL)
          var probe = buttonComponent.createObject(host, { text: "Probe", visible: false })
          probe.importance = "primary"
          if (contrast(probe.foreground, probe.background) < 4.5) throw new Error("Primary contrast failed")
          if (probe.background.toString() !== Commons.Color.accent.toString()) throw new Error("Primary ignores theme accent")
          probe.hasCursor = true
          var baseBrightness = probe.actionColor.r + probe.actionColor.g + probe.actionColor.b
          var hoverBrightness = probe.primaryFill.r + probe.primaryFill.g + probe.primaryFill.b
          if (baseBrightness < 2.999 && hoverBrightness <= baseBrightness) throw new Error("Primary hover did not brighten")
          if (Math.abs(probe.primaryFill.hsvHue - probe.actionColor.hsvHue) > 0.01) throw new Error("Primary hover changed hue")
          if (probe.primaryFill.a !== probe.actionColor.a) throw new Error("Primary hover changed alpha")
          if (contrast(probe.foreground, probe.primaryFill) < 4.5) throw new Error("Primary hover contrast failed")
          probe.hasCursor = false
          probe.destructive = true
          if (probe.background.toString() !== Commons.Color.urgent.toString()) throw new Error("Destructive ignores semantic color")
          if (contrast(probe.foreground, probe.background) < 4.5) throw new Error("Destructive contrast failed")
          probe.destructive = false
          probe.importance = "secondary"
          if (!probe.bordered || probe.background.a <= 0 || probe.background.a >= 1) throw new Error("Secondary hierarchy failed")
          probe.importance = "quiet"
          if (probe.bordered || probe.background.a !== 0) throw new Error("Quiet hierarchy failed")
          probe.clicked.connect(function() { root.accessiblePresses++ })
          if (probe.Accessible.name !== "Probe") throw new Error("Accessible button name missing")
          probe.Accessible.pressAction()
          probe.enabled = false
          probe.Accessible.pressAction()
          if (root.accessiblePresses !== 1) throw new Error("Accessible press ignores enabled state")
          if (probe.opacity !== 1) throw new Error("Brief disable flashed the button")
          root.disabledProbe = probe
          probe = buttonComponent.createObject(host, { text: "Hover", visible: false })
          probe.importance = "primary"
          probe.hasCursor = true
          root.hierarchyProbe = probe
          var content = root.popup.loadedContent
          var scroll = root.findNamed(content, "omonkey-scroll")
          var action = root.findNamed(library, "omonkey-import")
          content.height = 120
          scroll.revealFocus(action)
          if (scroll.contentY <= 0) throw new Error("Short panel did not reveal lower action")
          content.height = Qt.binding(function() { return content.implicitHeight })
          scroll.contentY = 0
        }
        if (root.step === 7) {
          if (root.hierarchyProbe.color.toString() !== root.hierarchyProbe.background.toString())
            throw new Error("Native color binding was not restored: " + root.hierarchyProbe.color
              + " vs " + root.hierarchyProbe.background + "; hot=" + root.hierarchyProbe.hot
              + "; focus=" + root.hierarchyProbe.activeFocus + "; selected=" + root.hierarchyProbe.selected)
          root.hierarchyProbe.destroy()
          root.hierarchyProbe = null
          var release = root.findNamed(root.popup.loadedContent, "omonkey-release-sounds")
          if (!release || release.enabled || !release.checked) throw new Error("Release capability guard failed")
          release.toggled()
          if (root.widget.controlsBusy) throw new Error("Unsupported release pack triggered a command")
          root.widget.daemonState = Object.assign({}, root.widget.daemonState,
            { releaseSounds: true, releaseEnabled: false })
          if (!release.enabled || release.checked) throw new Error("Release preference binding failed")
          release.toggled()
          var command = []
          for (var child of root.widget.data)
            if (child.command !== undefined && child.running !== undefined) command = child.command
          if (command[command.length - 2] !== "release-sounds" || command[command.length - 1] !== "on")
            throw new Error("Release switch sent an incorrect command")
          var audio = root.findNamed(root.popup.loadedContent, "omonkey-audio-status")
          root.widget.daemonState = Object.assign({}, root.widget.daemonState,
            { ready: true, releaseEnabled: true })
          var online = audio.text
          root.widget.connected = false
          if (audio.text === online) throw new Error("Offline audio status still reports ready")
          root.widget.connected = true
          root.widget.daemonState = Object.assign({}, root.widget.daemonState, { ready: false })
        }
        if (root.step === 9) {
          root.widget.refresh()
          root.checkRemovalKeys()
        }
        frame.height = root.popup.loadedContent.implicitHeight
        win.implicitHeight = frame.height + 40
      } else if (root.step === 4 || root.step === 6 || root.step === 8 || root.step === 10 || root.step === 12
                 || root.step === 14 || root.step === 16 || root.step === 18 || root.step === 20) {
        if (root.step === 4) {
          if (root.widget.pendingCommand !== null) throw new Error("Queued click did not drain")
          root.widget.connected = true
          root.widget.failure = ""
          if (root.findNamed(root.popup.loadedContent, "omonkey-favorite-eg-oreo") !== root.favoriteProbe)
            throw new Error("Favorite identity changed after polling")
          root.favoriteProbe.hasCursor = false
        }
        if (root.step === 6) {
          if (root.disabledProbe.opacity !== 0.5) throw new Error("Disabled styling missing")
          root.disabledProbe.enabled = true
          if (root.disabledProbe.opacity !== 1) throw new Error("Button stayed dim after enabling")
          root.disabledProbe.destroy()
          if (root.hierarchyProbe.color.toString() !== root.hierarchyProbe.primaryFill.toString())
            throw new Error("Rendered primary hover lost its filled color")
          root.hierarchyProbe.importance = "secondary"
          root.hierarchyProbe.hasCursor = false
        }
        if (root.step === 8) {
          root.widget.connected = true
          root.widget.failure = ""
          root.widget.daemonState = Object.assign({}, root.widget.daemonState, { releaseEnabled: true })
        }
        var name = root.step === 4 ? "playback" : root.step === 6 ? "library"
          : root.step === 8 ? "settings" : root.step === 10 ? "edit" : root.step === 12 ? "confirm"
          : root.step === 14 ? "empty-favorites" : root.step === 16 ? "no-results"
          : root.step === 18 ? "offline" : "playback-hover"
        frame.grabToImage(function(result) {
          result.saveToFile(OUTPUT + "/" + name + ".png")
          if (name === "playback") root.widget.navigate("library")
          else if (name === "library") root.widget.navigate("settings")
          else if (name === "settings") {
            root.widget.navigate("library")
            root.widget.editPack("custom-example")
          } else if (name === "edit") root.widget.confirmRemoval = true
          else if (name === "confirm") {
            root.widget.daemonState = Object.assign({}, root.widget.daemonState, { favorites: [] })
            root.widget.navigate("playback")
          } else if (name === "empty-favorites") {
            root.widget.navigate("library")
            root.widget.searchQuery = "No matching sound"
          } else if (name === "no-results") {
            root.widget.daemonState = Object.assign({}, root.widget.daemonState, { ready: true })
            root.widget.connected = false
            root.widget.failure = "Omonkey is unavailable."
            root.widget.navigate("settings")
          } else if (name === "offline") {
            root.widget.connected = true
            root.widget.failure = ""
            root.widget.navigate("playback")
            root.findNamed(root.popup.loadedContent, "omonkey-primary-preview").hasCursor = true
          }
        })
      } else if (root.step === 21) {
        console.log("PANEL_RENDER_OK")
        Qt.quit()
      }
      root.step++
      } catch (error) {
        console.log("PANEL_ERROR " + error)
        Qt.quit()
      }
    }
  }
}
'''
    packs = [{**entry, "installed": True, "builtin": True}
             for entry in json.loads(Path("src/catalog.json").read_text())]
    packs.append({"id": "custom-example", "name": "Imported <sound> & keyboard",
                  "installed": True, "imported": True})
    favorites = [pack["id"] for pack in packs[:3]] + ["custom-example"]
    template = template.replace("PACK_FIXTURE", json.dumps(packs))
    template = template.replace("FAVORITE_FIXTURE", json.dumps(favorites))
    template = template.replace("PLUGIN_URL", json.dumps((plugin / "Panel.qml").as_uri()))
    template = template.replace("BUTTON_URL", json.dumps((plugin / "OmonkeyButton.qml").as_uri()))
    template = template.replace("OUTPUT", json.dumps(str(output)))
    (config / "shell.qml").write_text(template)
    env = dict(os.environ, QT_QPA_PLATFORMTHEME="", QT_STYLE_OVERRIDE="", QML_IMPORT_PATH=str(config))
    try:
        result = subprocess.run(["quickshell", "-p", str(config), "--no-color"],
                                env=env, capture_output=True, text=True, timeout=15)
    except subprocess.TimeoutExpired as error:
        raise AssertionError((error.stdout or b"").decode() + (error.stderr or b"").decode()) from error
    log = result.stdout + result.stderr
    assert "PANEL_RENDER_OK" in log, log
    assert "REMOVAL_KEYS_OK" in log, log
    print("Removal keyboard regression passed: Return/Enter/Space, repeat, fresh press, disabled and accessible actions.")
    assert "select eg-oreo" in command_log.read_text().splitlines(), "Queued click was lost"
    assert "remove custom-example" in command_log.read_text().splitlines(), "Fresh confirmation was not dispatched"
    problems = [line for line in log.splitlines()
                if ("WARN" in line or "ERROR" in line) and (str(plugin) in line or "shell.qml" in line)]
    assert not problems, "\n".join(problems)
    for name in ("playback", "library", "settings", "edit", "confirm", "empty-favorites", "no-results", "offline", "playback-hover"):
        assert (output / f"{name}.png").is_file()
    print(f"Isolated lazy panel rendered without plugin QML errors: {output}")
