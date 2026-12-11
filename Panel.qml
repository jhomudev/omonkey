pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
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
  property var daemonState: ({ enabled: false, ready: false, packs: [], busy: false })
  property bool connected: false
  property bool pendingToggle: false
  property string failure: ""
  property string browserFailure: ""
  property bool libraryOpen: false
  property string libraryId: ""
  property string renameDraft: ""
  property bool confirmRemoval: false
  readonly property var libraryPack: Model.pack(daemonState, libraryId)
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
    if (control.running) return
    control.command = [executable].concat(args)
    control.running = true
  }
  function refresh() { run(["status"]) }
  function editPack(id) {
    libraryId = id
    renameDraft = libraryPack ? libraryPack.name : ""
    confirmRemoval = false
  }
  function toggleSounds() {
    if (control.running) { pendingToggle = !pendingToggle; return }
    run(["toggle"])
  }
  function changeVolume(value) {
    if (control.running || !root.connected) return
    var percent = Math.max(0, Math.min(100, Math.round(value)))
    root.daemonState = Object.assign({}, root.daemonState, { volume: percent })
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
          if (Model.imported(parsed).length === 0) root.libraryOpen = false
          root.failure = typeof parsed.error === "string" ? parsed.error : ""
        } else root.failure = strings.t("offline")
      }
    }
    onExited: function(code, status) {
      if (code !== 0 && !root.failure) root.failure = strings.t("offline")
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
      KeyboardMark {
        ink: root.sounding ? Commons.Color.accent : root.barForeground
      }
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
      property bool adjustingVolume: volumeSlider.dragging || packName.activeFocus
      implicitHeight: column.implicitHeight
      Keys.onEscapePressed: root.close()
      ColumnLayout {
        id: column
        width: parent.width
        spacing: Style.space(20)

        RowLayout {
          Layout.fillWidth: true
          spacing: Style.space(14)
          Rectangle {
            Layout.preferredWidth: Style.space(48)
            Layout.preferredHeight: Style.space(48)
            radius: Style.cornerRadius
            color: Commons.Util.alpha(root.sounding ? Commons.Color.accent : Commons.Color.popups.text, 0.10)
            KeyboardMark {
              anchors.centerIn: parent
              width: Style.space(32)
              height: Style.space(32)
              ink: root.sounding ? Commons.Color.accent : Commons.Color.popups.text
            }
          }
          ColumnLayout {
            Layout.fillWidth: true
            spacing: Style.space(4)
            Text {
              text: strings.t("title")
              textFormat: Text.PlainText
              color: Commons.Color.popups.text
              font.family: Style.font.family
              font.pixelSize: Style.font.title
              font.bold: true
            }
            RowLayout {
              Layout.fillWidth: true
              spacing: Style.space(6)
              Rectangle {
                Layout.preferredWidth: Style.space(6)
                Layout.preferredHeight: Style.space(6)
                radius: width / 2
                color: root.sounding ? Commons.Color.accent : Commons.Color.popups.text
                opacity: root.sounding ? 1 : 0.5
              }
              Text {
                Layout.fillWidth: true
                text: !root.connected ? strings.t("connecting")
                  : root.daemonState.paused ? strings.t(root.daemonState.pauseReason === "locked" ? "paused" : "lockUnknown")
                  : root.daemonState.enabled && !root.daemonState.ready ? strings.t("loading")
                  : strings.t(root.daemonState.enabled ? "on" : "off")
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Commons.Color.popups.text
                font.family: Style.font.family
                font.pixelSize: Style.font.caption
              }
            }
          }
          ToggleSwitch {
            checked: root.daemonState.enabled === true
            busy: control.running || !root.connected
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

        PanelSeparator {
          Layout.fillWidth: true
          foreground: Commons.Color.popups.text
        }

        Dropdown {
          Layout.fillWidth: true
          visible: !root.libraryOpen
          label: strings.t("keyboard")
          options: Model.keyboards(root.daemonState, strings.t("allKeyboards"),
            strings.t("missingKeyboard").arg(root.daemonState.keyboardSelection || ""))
          value: root.daemonState.keyboardSelection || "all"
          enabled: root.connected && !control.running
          onChanged: function(value) { root.run(["keyboard", value]) }
        }

        RowLayout {
          visible: !root.libraryOpen
          Layout.fillWidth: true
          spacing: Style.space(8)
          Dropdown {
            id: soundPicker
            Layout.fillWidth: true
            label: strings.t("installed")
            rowHeight: moreButton.implicitHeight
            options: Model.installed(root.daemonState)
            value: root.daemonState.selected || ""
            enabled: root.connected && !control.running
            onChanged: function(value) { root.run(["select", value]) }
            // shortcut: Omarchy 4.5 has no trigger palette API; replace when it exposes one.
            readonly property var triggerSurface: children[0].children[1]
            readonly property var triggerTexts: triggerSurface.children.filter(function(child) {
              return child.font !== undefined
            })
            readonly property color triggerInk: Model.accentInk(Commons.Color.accent.r, Commons.Color.accent.g, Commons.Color.accent.b)
            Binding {
              target: soundPicker.triggerSurface
              property: "color"
              value: Commons.Color.accent
            }
            Binding {
              target: soundPicker.triggerTexts[0]
              property: "color"
              value: soundPicker.triggerInk
            }
            Binding {
              target: soundPicker.triggerTexts[1]
              property: "color"
              value: soundPicker.triggerInk
            }
            Binding {
              target: soundPicker.triggerTexts[0]
              property: "font.bold"
              value: true
            }
          }
          Button {
            id: moreButton
            Layout.alignment: Qt.AlignBottom
            implicitHeight: Math.max(Style.spacing.controlHeight, Style.font.icon + Style.space(12))
            implicitWidth: implicitHeight
            tooltipText: strings.t("browsePacks")
            focusable: true
            Accessible.name: strings.t("browsePacks")
            Accessible.role: Accessible.Button
            Canvas {
              anchors.centerIn: parent
              width: Style.space(18)
              height: Style.space(18)
              property color ink: Commons.Color.accent
              onInkChanged: requestPaint()
              onWidthChanged: requestPaint()
              onHeightChanged: requestPaint()
              onPaint: {
                var c = getContext("2d")
                c.reset()
                c.scale(width / 24, height / 24)
                c.strokeStyle = ink
                c.lineWidth = 2
                c.lineCap = "round"
                c.lineJoin = "round"
                c.beginPath()
                // Tabler Icons stack-plus, MIT; see THIRD_PARTY_NOTICES.md.
                c.moveTo(12, 4); c.lineTo(4, 8); c.lineTo(12, 12)
                c.lineTo(20, 8); c.lineTo(12, 4)
                c.moveTo(4, 12); c.lineTo(12, 16)
                c.moveTo(4, 16); c.lineTo(12, 20)
                c.moveTo(16, 19); c.lineTo(22, 19)
                c.moveTo(19, 16); c.lineTo(19, 22)
                c.stroke()
              }
            }
            onClicked: {
              root.browserFailure = ""
              if (Qt.openUrlExternally("https://mechvibes.com/sound-packs"))
                root.close()
              else root.browserFailure = strings.t("browserError")
            }
          }
        }
        Button {
          visible: !root.libraryOpen
          Layout.fillWidth: true
          Layout.topMargin: -Style.space(12)
          text: strings.t("preview")
          focusable: true
          bordered: true
          background: Commons.Util.alpha(Commons.Color.accent, 0.10)
          foreground: Commons.Color.popups.text
          verticalPadding: Style.space(10)
          enabled: root.connected && !root.daemonState.paused && !control.running
          onClicked: root.run(["preview"])
        }
        ColumnLayout {
          visible: !root.libraryOpen
          Layout.fillWidth: true
          spacing: Style.space(4)
          RowLayout {
            Layout.fillWidth: true
            Text {
              Layout.fillWidth: true
              text: strings.t("volume")
              textFormat: Text.PlainText
              color: Commons.Color.popups.text
              font.family: Style.font.family
              font.pixelSize: Style.font.body
            }
            Text {
              text: strings.t("percent").arg(Commons.I18n.formatNumber(Math.round(volumeSlider.liveValue)))
              textFormat: Text.PlainText
              color: Commons.Color.popups.text
              font.family: Style.font.family
              font.pixelSize: Style.font.caption
              font.bold: true
            }
          }
          PanelSlider {
            id: volumeSlider
            Layout.fillWidth: true
            bar: root.bar
            minimum: 0
            maximum: 100
            step: 5
            integer: true
            value: typeof root.daemonState.volume === "number" ? root.daemonState.volume : 100
            enabled: root.connected && !control.running
            activeFocusOnTab: true
            Accessible.role: Accessible.Slider
            Accessible.name: strings.t("volume")
            Accessible.description: strings.t("percent").arg(Commons.I18n.formatNumber(Math.round(liveValue)))
            onReleased: function(value) { root.changeVolume(value) }
            Keys.onLeftPressed: root.changeVolume(value + (LayoutMirroring.enabled ? step : -step))
            Keys.onRightPressed: root.changeVolume(value + (LayoutMirroring.enabled ? -step : step))
            Keys.onUpPressed: root.changeVolume(value + step)
            Keys.onDownPressed: root.changeVolume(value - step)
            Keys.onPressed: function(event) {
              if (event.key === Qt.Key_Home) root.changeVolume(minimum)
              else if (event.key === Qt.Key_End) root.changeVolume(maximum)
              else return
              event.accepted = true
            }
            Rectangle {
              anchors.fill: parent
              color: "transparent"
              border.color: Commons.Color.accent
              border.width: 1
              radius: Style.cornerRadius
              visible: parent.activeFocus
            }
          }
        }
        PanelSeparator {
          visible: !root.libraryOpen
          Layout.fillWidth: true
          foreground: Commons.Color.popups.text
        }
        Button {
          visible: !root.libraryOpen
          Layout.fillWidth: true
          text: strings.t(root.daemonState.importing ? "importing" : "importPack")
          focusable: true
          foreground: Commons.Color.popups.text
          enabled: root.connected && !control.running && !root.daemonState.busy
          onClicked: root.run(["import"])
        }
        Button {
          Layout.fillWidth: true
          visible: root.libraryOpen || Model.imported(root.daemonState).length > 0
          text: strings.t(root.libraryOpen ? "backToSounds" : "managePacks")
          focusable: true
          enabled: root.connected && !control.running && !root.daemonState.busy
          onClicked: {
            root.libraryOpen = !root.libraryOpen
            if (root.libraryOpen) root.editPack(Model.imported(root.daemonState)[0].value)
          }
        }
        ColumnLayout {
          Layout.fillWidth: true
          visible: root.libraryOpen
          spacing: Style.space(8)
          Dropdown {
            Layout.fillWidth: true
            label: strings.t("importedSounds")
            options: Model.imported(root.daemonState)
            value: root.libraryId
            enabled: !control.running && !root.daemonState.busy
            onChanged: function(value) { root.editPack(value) }
          }
          Button {
            Layout.fillWidth: true
            text: strings.t("preview")
            focusable: true
            enabled: root.libraryPack !== null && !root.daemonState.paused && !control.running
            onClicked: root.run(["preview", root.libraryId])
          }
          TextField {
            id: packName
            Layout.fillWidth: true
            text: root.renameDraft
            maximumLength: 80
            placeholderText: strings.t("packName")
            Accessible.name: strings.t("packName")
            foreground: Commons.Color.popups.text
            enabled: root.libraryPack !== null && !control.running && !root.daemonState.busy
            onTextEdited: root.renameDraft = text
            onAccepted: if (text.trim().length > 0) root.run(["rename", root.libraryId, text])
          }
          Button {
            Layout.fillWidth: true
            text: strings.t("renamePack")
            focusable: true
            enabled: root.libraryPack !== null && root.renameDraft.trim().length > 0
              && !control.running && !root.daemonState.busy
            onClicked: root.run(["rename", root.libraryId, root.renameDraft])
          }
          Text {
            Layout.fillWidth: true
            visible: root.libraryId === root.daemonState.selected || root.confirmRemoval
            text: strings.t(root.libraryId === root.daemonState.selected ? "removeSelected" : "removeWarning")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: Commons.Color.popups.text
            font.family: Style.font.family
            font.pixelSize: Style.font.caption
          }
          RowLayout {
            Layout.fillWidth: true
            Button {
              Layout.fillWidth: true
              text: strings.t(root.confirmRemoval ? "confirmRemove" : "removePack")
              focusable: true
              enabled: root.libraryPack !== null && root.libraryId !== root.daemonState.selected
                && !control.running && !root.daemonState.busy
              onClicked: {
                if (root.confirmRemoval) {
                  root.run(["remove", root.libraryId])
                  root.confirmRemoval = false
                } else root.confirmRemoval = true
              }
            }
            Button {
              visible: root.confirmRemoval
              text: strings.t("cancel")
              focusable: true
              onClicked: root.confirmRemoval = false
            }
          }
        }

        ColumnLayout {
          Layout.fillWidth: true
          spacing: Style.space(6)
          visible: !root.libraryOpen && Model.available(root.daemonState).length > 0
          Text {
            text: strings.t(root.daemonState.downloading ? "downloading" : "more")
            textFormat: Text.PlainText
            color: Commons.Color.popups.text
            font.family: Style.font.family
            font.pixelSize: Style.font.caption
            font.bold: true
          }
          Repeater {
            model: Model.available(root.daemonState)
            delegate: RowLayout {
              id: packRow
              required property var modelData
              Layout.fillWidth: true
              Text {
                Layout.fillWidth: true
                text: packRow.modelData.name
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Commons.Color.popups.text
                font.family: Style.font.family
                font.pixelSize: Style.font.body
              }
              Button {
                text: strings.t(packRow.modelData.upgradeAvailable ? "upgrade" : "download")
                focusable: true
                enabled: !root.daemonState.busy && !control.running
                onClicked: root.run(["download", packRow.modelData.id])
              }
            }
          }
        }
        Text {
          Layout.fillWidth: true
          visible: root.browserFailure !== "" || root.failure !== ""
          text: root.browserFailure || root.failure
          textFormat: Text.PlainText
          wrapMode: Text.WrapAnywhere
          color: Commons.Color.popups.text
          font.family: Style.font.family
          font.pixelSize: Style.font.caption
          Accessible.role: Accessible.AlertMessage
        }
        Button {
          visible: !root.connected
          text: strings.t("retry")
          focusable: true
          onClicked: root.refresh()
        }
        Text {
          Layout.fillWidth: true
          text: strings.t("privacy")
          textFormat: Text.PlainText
          wrapMode: Text.WordWrap
          color: Commons.Color.popups.text
          font.family: Style.font.family
          font.pixelSize: Style.font.caption
        }
      }
    }
  }
}
