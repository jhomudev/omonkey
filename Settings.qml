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
  PanelSeparator { Layout.fillWidth: true }
  OmonkeyText { text: view.labels.t("privacyTitle"); font.bold: true }
  OmonkeyText {
    Layout.fillWidth: true
    text: view.labels.t("privacyDetails")
    font.pixelSize: Style.font.caption
  }
}
