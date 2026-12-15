pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import qs.Commons
import qs.Ui
import "Model.js" as Model

ColumnLayout {
  id: view
  required property var controller
  required property var labels
  spacing: Style.space(16)
  Dropdown {
    Layout.fillWidth: true
    label: view.labels.t("keyboard")
    options: Model.keyboards(view.controller.daemonState, view.labels.t("allKeyboards"),
      view.labels.t("missingKeyboard").arg(view.controller.daemonState.keyboardSelection || ""))
    value: view.controller.daemonState.keyboardSelection || "all"
    enabled: !view.controller.controlsBusy
    onChanged: function(value) { view.controller.run(["keyboard", value]) }
  }
  OmonkeyText {
    Layout.fillWidth: true
    text: view.labels.t("keyboardHelp")
    font.pixelSize: Style.font.caption
  }
  PanelSeparator { Layout.fillWidth: true }
  OmonkeyText { Layout.fillWidth: true; text: view.labels.t("whyNoSound"); font.bold: true }
  OmonkeyText {
    Layout.fillWidth: true
    text: view.labels.t(Model.soundDiagnostic(view.controller.connected, view.controller.daemonState))
  }
  PanelSeparator { Layout.fillWidth: true }
  OmonkeyText { text: view.labels.t("audioStatus"); font.bold: true }
  OmonkeyText {
    Layout.fillWidth: true
    objectName: "omonkey-audio-status"
    text: view.labels.t(!view.controller.connected ? "audioUnknown"
      : view.controller.daemonState.ready ? "audioReady" : "audioIdle")
  }
  OmonkeyText {
    Layout.fillWidth: true
    text: view.labels.t(view.controller.daemonState.releaseSounds ? "releaseAvailable" : "pressOnly")
    font.pixelSize: Style.font.caption
  }
  RowLayout {
    Layout.fillWidth: true
    spacing: Style.space(12)
    OmonkeyText {
      Layout.fillWidth: true
      text: view.labels.t("releaseSetting")
    }
    ToggleSwitch {
      id: releaseSwitch
      objectName: "omonkey-release-sounds"
      checked: view.controller.daemonState.releaseEnabled !== false
      enabled: view.controller.connected && view.controller.daemonState.releaseSounds === true
      busy: view.controller.controlsBusy
      activeFocusOnTab: true
      hasCursor: activeFocus
      opacity: enabled ? 1 : 0.5
      Accessible.role: Accessible.CheckBox
      Accessible.name: view.labels.t("releaseSetting")
      Accessible.checked: checked
      function change() {
        if (enabled && !busy)
          view.controller.run(["release-sounds", checked ? "off" : "on"])
      }
      onToggled: change()
      Keys.onSpacePressed: change()
      Keys.onReturnPressed: change()
      Keys.onEnterPressed: change()
      Accessible.onPressAction: change()
      Accessible.onToggleAction: change()
    }
  }
  PanelSeparator { Layout.fillWidth: true }
  OmonkeyText { text: view.labels.t("privacyTitle"); font.bold: true }
  OmonkeyText {
    Layout.fillWidth: true
    text: view.labels.t("privacyDetails")
    font.pixelSize: Style.font.caption
  }
}
