pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import qs.Commons
import qs.Commons as Commons
import qs.Ui
import "Model.js" as Model

ColumnLayout {
  id: view
  required property var controller
  required property var labels
  readonly property bool adjustingVolume: volumeSlider.dragging
  spacing: Style.space(16)

  RowLayout {
    Layout.fillWidth: true
    OmonkeyText {
      Layout.fillWidth: true
      text: view.labels.t("favorites")
      font.bold: true
    }
    OmonkeyButton {
      text: view.labels.t("viewAll")
      focusable: true
      onClicked: { view.controller.favoritesOnly = true; view.controller.navigate("library") }
    }
  }
  OmonkeyText {
    Layout.fillWidth: true
    visible: Model.favoritePacks(view.controller.daemonState).length === 0
    text: view.labels.t("noFavorites")
    font.pixelSize: Style.font.caption
  }
  GridLayout {
    Layout.fillWidth: true
    columns: 2
    columnSpacing: Style.space(8)
    rowSpacing: Style.space(8)
    Repeater {
      model: Model.favoritePacks(JSON.parse(view.controller.librarySnapshot)).slice(0, 4)
      delegate: OmonkeyButton {
        id: favorite
        required property var modelData
        objectName: "omonkey-favorite-" + modelData.id
        selected: modelData.id === view.controller.daemonState.selected
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        implicitHeight: Style.space(72)
        focusable: true
        bordered: true
        background: selected ? Commons.Util.alpha(Commons.Color.accent, 0.14) : "transparent"
        enabled: !view.controller.controlsBusy
        Accessible.name: modelData.name
        onClicked: view.controller.run(["select", modelData.id])
        ColumnLayout {
          anchors.fill: parent
          anchors.margins: Style.space(10)
          spacing: Style.space(4)
          OmonkeyText {
            Layout.fillWidth: true
            text: favorite.modelData.name
            font.bold: true
            maximumLineCount: 2
            elide: Text.ElideRight
          }
          OmonkeyText {
            text: view.labels.t(favorite.selected ? "activeSound" : "useSound")
            color: favorite.selected ? Commons.Color.accent : Commons.Color.popups.text
            font.pixelSize: Style.font.caption
          }
        }
      }
    }
  }
  PanelSeparator { Layout.fillWidth: true }
  OmonkeyText { text: view.labels.t("currentSound"); font.pixelSize: Style.font.caption }
  RowLayout {
    Layout.fillWidth: true
    OmonkeyText {
      Layout.fillWidth: true
      text: (Model.pack(view.controller.daemonState, view.controller.daemonState.selected) || {}).name || ""
      font.bold: true
    }
    OmonkeyButton {
      importance: "secondary"
      text: view.labels.t("changeSound")
      focusable: true
      onClicked: { view.controller.favoritesOnly = false; view.controller.navigate("library") }
    }
  }
  RowLayout {
    Layout.fillWidth: true
    OmonkeyButton {
      Layout.fillWidth: true
      importance: "primary"
      objectName: "omonkey-primary-preview"
      text: view.labels.t("preview")
      focusable: true
      enabled: !view.controller.controlsBusy && !view.controller.daemonState.paused
      onClicked: view.controller.run(["preview"])
    }
    OmonkeyButton {
      Layout.fillWidth: true
      importance: "secondary"
      text: view.labels.t(view.controller.daemonState.enabled ? "silence" : "enableSounds")
      focusable: true
      enabled: !view.controller.controlsBusy
      onClicked: view.controller.toggleSounds()
    }
  }
  RowLayout {
    Layout.fillWidth: true
    OmonkeyText { Layout.fillWidth: true; text: view.labels.t("volume") }
    OmonkeyText {
      text: view.labels.t("percent").arg(Commons.I18n.formatNumber(Math.round(volumeSlider.liveValue)))
      font.pixelSize: Style.font.caption
    }
  }
  PanelSlider {
    id: volumeSlider
    objectName: "omonkey-volume"
    Layout.fillWidth: true
    bar: view.controller.bar
    minimum: 0
    maximum: 100
    step: 5
    integer: true
    value: typeof view.controller.daemonState.volume === "number" ? view.controller.daemonState.volume : 100
    enabled: !view.controller.controlsBusy
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: view.labels.t("volume")
    Accessible.description: view.labels.t("percent").arg(Commons.I18n.formatNumber(Math.round(liveValue)))
    onReleased: function(value) { view.controller.changeVolume(value) }
    Keys.onLeftPressed: view.controller.changeVolume(value + (LayoutMirroring.enabled ? step : -step))
    Keys.onRightPressed: view.controller.changeVolume(value + (LayoutMirroring.enabled ? -step : step))
    Keys.onUpPressed: view.controller.changeVolume(value + step)
    Keys.onDownPressed: view.controller.changeVolume(value - step)
    Keys.onPressed: function(event) {
      if (event.key === Qt.Key_Home) view.controller.changeVolume(minimum)
      else if (event.key === Qt.Key_End) view.controller.changeVolume(maximum)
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
  PanelSeparator { Layout.fillWidth: true }
  RowLayout {
    Layout.fillWidth: true
    OmonkeyButton {
      Layout.fillWidth: true
      importance: "secondary"
      text: view.labels.t("soundPacks")
      focusable: true
      onClicked: { view.controller.favoritesOnly = false; view.controller.navigate("library") }
    }
    OmonkeyButton {
      Layout.fillWidth: true
      text: view.labels.t("settings")
      focusable: true
      onClicked: view.controller.navigate("settings")
    }
  }
}
