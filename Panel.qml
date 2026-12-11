pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Quickshell
import Quickshell.Io
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "Model.js" as Model

Panel {
  id: root
  moduleName: "local.omonkey"
  ipcTarget: "local.omonkey"
  manageIpc: false
  implicitWidth: button.implicitWidth
  implicitHeight: button.implicitHeight
  property var daemonState: ({ enabled: false, ready: false, packs: [], favorites: [], busy: false })
  property bool connected: false
  property bool pendingToggle: false
  property string failure: ""
  property string browserFailure: ""
  property string page: "playback"
  property string libraryId: ""
  property string renameDraft: ""
  property string searchQuery: ""
  property bool favoritesOnly: false
  property bool confirmRemoval: false
  readonly property var libraryPack: Model.pack(daemonState, libraryId)
  // Status-only polls must not reset the library's list model and scroll position.
  readonly property string librarySnapshot: JSON.stringify({
    packs: daemonState.packs || [], favorites: daemonState.favorites || []
  })
  property bool statusRequest: false
  property var pendingCommand: null
  readonly property bool controlsBusy: !connected || (control.running && !statusRequest) || pendingCommand !== null
  readonly property bool sounding: connected && daemonState.enabled === true && daemonState.ready === true
    && daemonState.captureActive === true && !daemonState.paused
  readonly property string executable: Quickshell.env("HOME") + "/.local/bin/omonkey"

  component KeyboardMark: Canvas {
    implicitWidth: 24
    implicitHeight: 24
    property color ink: Commons.Color.popups.text
    onInkChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
      var c = getContext("2d")
      c.reset()
      c.scale(width / 24, height / 24)
      c.strokeStyle = ink
      c.lineWidth = 1.6
      c.lineJoin = "round"
      c.strokeRect(2, 5, 20, 14)
      for (let row = 0; row < 2; row++)
        for (let col = 0; col < 5; col++)
          c.strokeRect(5 + col * 3, 8 + row * 3, 0.6, 0.6)
      c.beginPath(); c.moveTo(7, 16); c.lineTo(17, 16); c.stroke()
    }
  }

  Commons.Translations { id: strings; directory: Qt.resolvedUrl("i18n") }
  Commons.ShellIpc {
    target: "local.omonkey"
    function open(): void { root.open() }
    function close(): void { root.close() }
    function show(): void { root.open() }
    function hide(): void { root.close() }
    function toggle(): void { root.toggle() }
    function toggleSounds(): void { root.toggleSounds() }
  }
  function run(args) {
    if (control.running) {
      // A click during a read-only poll must not be discarded.
      if (statusRequest && args[0] !== "status" && pendingCommand === null)
        pendingCommand = args.slice()
      return
    }
    statusRequest = args[0] === "status"
    control.command = [executable].concat(args)
    control.running = true
  }
  function refresh() { run(["status"]) }
  function navigate(destination) {
    page = destination
    libraryId = ""
    confirmRemoval = false
    if (panel.loadedContent) panel.loadedContent.resetScroll()
  }
  function editPack(id) {
    libraryId = id
    renameDraft = libraryPack ? libraryPack.name : ""
    confirmRemoval = false
  }
  function toggleFavorite(id) {
    run(["favorite", id, Model.isFavorite(daemonState, id) ? "off" : "on"])
  }
  function browsePacks() {
    browserFailure = ""
    if (Qt.openUrlExternally("https://mechvibes.com/sound-packs")) close()
    else browserFailure = strings.t("browserError")
  }
  function toggleSounds() {
    if (control.running) { pendingToggle = !pendingToggle; return }
    run(["toggle"])
  }
  function changeVolume(value) {
    if (controlsBusy) return
    var percent = Math.max(0, Math.min(100, Math.round(value)))
    daemonState = Object.assign({}, daemonState, { volume: percent })
    run(["volume", String(percent)])
  }
  Component.onCompleted: refresh()
  onOpenedChanged: if (opened) refresh()
  Process {
    id: control
    stdout: StdioCollector {
      onStreamFinished: {
        var parsed = Model.parse(text)
        root.connected = parsed !== null
        if (parsed) {
          root.daemonState = parsed
          if (root.libraryId && !Model.pack(parsed, root.libraryId)) root.libraryId = ""
          root.failure = typeof parsed.error === "string" ? parsed.error : ""
        } else root.failure = strings.t("offline")
      }
    }
    onExited: function(code, status) {
      if (code !== 0 && !root.failure) root.failure = strings.t("offline")
      if (root.pendingCommand !== null) {
        Qt.callLater(function() {
          var args = root.pendingCommand
          root.pendingCommand = null
          root.run(args)
        })
      }
      if (root.pendingToggle) {
        root.pendingToggle = false
        Qt.callLater(root.toggleSounds)
      }
    }
  }
  Timer {
    interval: 1500
    repeat: true
    running: root.opened && !(panel.loadedContent && panel.loadedContent.adjustingVolume)
    onTriggered: root.refresh()
  }
  BarIconButton {
    id: button
    anchors.fill: parent
    bar: root.bar
    tooltipText: "Omonkey"
    iconComponent: Component {
      KeyboardMark { ink: root.sounding ? Commons.Color.accent : root.barForeground }
    }
    onPressed: function(b) {
      if (b === Qt.MiddleButton) root.toggleSounds()
      else root.toggle()
    }
  }
  KeyboardPanel {
    id: panel
    anchorItem: button
    owner: root
    bar: root.bar
    open: root.opened
    focusTarget: panel.loadedContent
    contentWidth: panel.fittedContentWidth(Style.space(400))
    contentHeight: panel.fittedContentHeight(panel.loadedContentHeight)
    content: FocusScope {
      property bool adjustingVolume: playback.adjustingVolume || library.editingText
      implicitHeight: Math.min(column.implicitHeight, Style.space(680))
      function resetScroll() { scroll.contentY = 0 }
      Keys.onEscapePressed: {
        if (root.libraryId) { root.libraryId = ""; root.confirmRemoval = false }
        else if (root.page !== "playback") root.navigate("playback")
        else root.close()
      }
      Flickable {
        id: scroll
        objectName: "omonkey-scroll"
        anchors.fill: parent
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        readonly property Item focusedItem: Window.activeFocusItem
        onFocusedItemChanged: Qt.callLater(revealFocus)
        function revealFocus(item) {
          item = item || focusedItem
          var ancestor = item
          while (ancestor && ancestor !== column) ancestor = ancestor.parent
          if (!item || ancestor !== column) return
          var top = item.mapToItem(scroll.contentItem, 0, 0).y
          contentY = Model.revealPosition(contentY, height, contentHeight, top, item.height)
        }
        ColumnLayout {
          id: column
          width: scroll.width
          spacing: Style.space(16)
          RowLayout {
            Layout.fillWidth: true
            spacing: Style.space(12)
            OmonkeyButton {
              visible: root.page !== "playback"
              text: "󰁍"
              tooltipText: strings.t("backToSounds")
              Accessible.name: strings.t("backToSounds")
              focusable: true
              onClicked: root.navigate("playback")
              scale: Commons.I18n.rightToLeft ? -1 : 1
            }
            KeyboardMark {
              visible: root.page === "playback"
              Layout.preferredWidth: Style.space(32)
              Layout.preferredHeight: Style.space(32)
              ink: root.sounding ? Commons.Color.accent : Commons.Color.popups.text
            }
            ColumnLayout {
              Layout.fillWidth: true
              spacing: Style.space(4)
              OmonkeyText {
                text: strings.t(root.page === "playback" ? "title" : root.page === "library" ? "soundPacks" : "settings")
                font.pixelSize: Style.font.title
                font.bold: true
              }
              OmonkeyText {
                Layout.fillWidth: true
                visible: root.page === "playback"
                text: !root.connected ? strings.t(root.failure ? "serviceUnavailable" : "connecting")
                  : root.daemonState.paused ? strings.t(root.daemonState.pauseReason === "locked" ? "paused" : "lockUnknown")
                  : root.daemonState.enabled && !root.daemonState.ready ? strings.t("loading")
                  : strings.t(root.daemonState.enabled ? "on" : "off")
                font.pixelSize: Style.font.caption
              }
            }
            ToggleSwitch {
              visible: root.page === "playback"
              checked: root.daemonState.enabled === true
              busy: root.controlsBusy
              activeFocusOnTab: true
              Accessible.role: Accessible.CheckBox
              Accessible.name: strings.t("enabled")
              Accessible.checked: checked
              onToggled: root.toggleSounds()
              Keys.onSpacePressed: if (!busy) root.toggleSounds()
              Keys.onReturnPressed: if (!busy) root.toggleSounds()
              hasCursor: activeFocus
            }
          }
          PanelSeparator { Layout.fillWidth: true }
          Playback {
            id: playback
            Layout.fillWidth: true
            visible: root.page === "playback"
            controller: root
            labels: strings
          }
          Library {
            id: library
            objectName: "omonkey-library"
            Layout.fillWidth: true
            visible: root.page === "library"
            controller: root
            labels: strings
          }
          Settings {
            Layout.fillWidth: true
            visible: root.page === "settings"
            controller: root
            labels: strings
          }
          OmonkeyText {
            Layout.fillWidth: true
            visible: root.browserFailure !== "" || root.failure !== ""
            text: root.browserFailure || root.failure
            wrapMode: Text.WrapAnywhere
            font.pixelSize: Style.font.caption
            Accessible.role: Accessible.AlertMessage
          }
          OmonkeyButton {
            visible: !root.connected
            importance: "primary"
            text: strings.t("retry")
            focusable: true
            onClicked: root.refresh()
          }
        }
      }
    }
  }
}
