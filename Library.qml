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
  readonly property bool editingText: search.activeFocus || packName.activeFocus
  readonly property var results: Model.searchPacks(JSON.parse(controller.librarySnapshot), controller.searchQuery, controller.favoritesOnly)
  readonly property bool editing: controller.libraryPack !== null && controller.libraryPack.imported === true
  spacing: Style.space(12)

  RowLayout {
    Layout.fillWidth: true
    visible: !view.editing
    TextField {
      id: search
      Layout.fillWidth: true
      text: view.controller.searchQuery
      maximumLength: 80
      placeholderText: view.labels.t("searchSounds")
      Accessible.name: view.labels.t("searchSounds")
      foreground: Commons.Color.popups.text
      onTextEdited: view.controller.searchQuery = text
    }
    OmonkeyButton {
      objectName: "omonkey-clear-search"
      text: view.labels.t("clearSearch")
      visible: view.controller.searchQuery.length > 0
      onClicked: { view.controller.searchQuery = ""; search.forceActiveFocus() }
    }
  }
  RowLayout {
    Layout.fillWidth: true
    visible: !view.editing
    OmonkeyButton {
      text: view.labels.t("allSounds")
      selected: !view.controller.favoritesOnly
      focusable: true
      onClicked: view.controller.favoritesOnly = false
    }
    OmonkeyButton {
      text: view.labels.t("favorites")
      selected: view.controller.favoritesOnly
      focusable: true
      onClicked: view.controller.favoritesOnly = true
    }
    OmonkeyText {
      Layout.fillWidth: true
      horizontalAlignment: Text.AlignRight
      text: view.labels.tn("packCount", view.results.length).arg(Commons.I18n.formatNumber(view.results.length))
      font.pixelSize: Style.font.caption
    }
  }
  OmonkeyText {
    Layout.fillWidth: true
    visible: !view.editing && view.results.length === 0
    text: view.labels.t(view.controller.searchQuery.trim() ? "noSearchResults" : "noFavorites")
  }
  ListView {
    id: list
    Layout.fillWidth: true
    Layout.preferredHeight: Math.min(contentHeight, Style.space(340))
    visible: !view.editing && view.results.length > 0
    clip: true
    spacing: Style.space(8)
    boundsBehavior: Flickable.StopAtBounds
    model: view.results
    onModelChanged: contentY = 0
    delegate: Rectangle {
      id: packRow
      required property var modelData
      required property int index
      readonly property bool selected: modelData.id === view.controller.daemonState.selected
      width: list.width
      height: packContent.implicitHeight + Style.space(20)
      radius: Style.cornerRadius
      color: Commons.Util.alpha(selected ? Commons.Color.accent : Commons.Color.popups.text, selected ? 0.12 : 0.04)
      function reveal() { list.positionViewAtIndex(index, ListView.Contain) }
      RowLayout {
        id: packContent
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: Style.space(8) }
        spacing: Style.space(6)
        OmonkeyButton {
          text: "󰐊"
          tooltipText: view.labels.t("preview")
          Accessible.name: view.labels.t("previewNamed").arg(packRow.modelData.name)
          focusable: true
          enabled: !view.controller.controlsBusy && !view.controller.daemonState.paused
          onActiveFocusChanged: if (activeFocus) packRow.reveal()
          onClicked: view.controller.run(["preview", packRow.modelData.id])
        }
        ColumnLayout {
          Layout.fillWidth: true
          spacing: Style.space(4)
          OmonkeyText {
            Layout.fillWidth: true
            text: packRow.modelData.name
            maximumLineCount: 2
            elide: Text.ElideRight
            font.bold: packRow.selected
          }
          OmonkeyText {
            text: view.labels.t(packRow.modelData.imported ? "importedSound" : "includedSound")
            font.pixelSize: Style.font.caption
          }
        }
        OmonkeyButton {
          text: Model.isFavorite(view.controller.daemonState, packRow.modelData.id) ? "󰓎" : "󰓒"
          tooltipText: view.labels.t(Model.isFavorite(view.controller.daemonState, packRow.modelData.id) ? "removeFavorite" : "addFavorite")
          Accessible.name: tooltipText
          focusable: true
          foreground: Model.isFavorite(view.controller.daemonState, packRow.modelData.id) ? Commons.Color.accent : Commons.Color.popups.text
          enabled: !view.controller.controlsBusy
          onActiveFocusChanged: if (activeFocus) packRow.reveal()
          onClicked: view.controller.toggleFavorite(packRow.modelData.id)
        }
        OmonkeyButton {
          visible: !packRow.selected
          importance: "secondary"
          text: view.labels.t("useSound")
          focusable: true
          enabled: !packRow.selected && !view.controller.controlsBusy
          onActiveFocusChanged: if (activeFocus) packRow.reveal()
          onClicked: view.controller.run(["select", packRow.modelData.id])
        }
        OmonkeyText {
          visible: packRow.selected
          text: view.labels.t("activeSound")
          color: Commons.Color.accent
          font.bold: true
        }
        OmonkeyButton {
          visible: packRow.modelData.imported === true
          text: "󰏫"
          tooltipText: view.labels.t("managePack")
          Accessible.name: tooltipText
          focusable: true
          enabled: !view.controller.controlsBusy && !view.controller.daemonState.busy
          onActiveFocusChanged: if (activeFocus) packRow.reveal()
          onClicked: view.controller.editPack(packRow.modelData.id)
        }
      }
    }
  }
  ColumnLayout {
    Layout.fillWidth: true
    visible: view.editing
    spacing: Style.space(12)
    OmonkeyText {
      Layout.fillWidth: true
      text: view.controller.libraryPack ? view.controller.libraryPack.name : ""
      font.bold: true
    }
    TextField {
      id: packName
      Layout.fillWidth: true
      text: view.controller.renameDraft
      maximumLength: 80
      placeholderText: view.labels.t("packName")
      Accessible.name: view.labels.t("packName")
      foreground: Commons.Color.popups.text
      enabled: !view.controller.controlsBusy && !view.controller.daemonState.busy
      onTextEdited: view.controller.renameDraft = text
      onAccepted: if (text.trim()) view.controller.run(["rename", view.controller.libraryId, text])
    }
    OmonkeyButton {
      Layout.fillWidth: true
      importance: view.controller.confirmRemoval ? "secondary" : "primary"
      text: view.labels.t("renamePack")
      focusable: true
      enabled: !view.controller.controlsBusy && !view.controller.daemonState.busy && view.controller.renameDraft.trim().length > 0
      onClicked: view.controller.run(["rename", view.controller.libraryId, view.controller.renameDraft])
    }
    OmonkeyText {
      Layout.fillWidth: true
      visible: view.controller.confirmRemoval || view.controller.libraryId === view.controller.daemonState.selected
      text: view.labels.t(view.controller.libraryId === view.controller.daemonState.selected ? "removeSelected" : "removeWarning")
      font.pixelSize: Style.font.caption
    }
    RowLayout {
      Layout.fillWidth: true
      OmonkeyButton {
        Layout.fillWidth: true
        importance: view.controller.confirmRemoval ? "primary" : "quiet"
        destructive: true
        objectName: "omonkey-remove"
        text: view.labels.t(view.controller.confirmRemoval ? "confirmRemove" : "removePack")
        focusable: true
        enabled: !view.controller.controlsBusy && !view.controller.daemonState.busy
          && view.controller.libraryId !== view.controller.daemonState.selected
        onClicked: {
          if (view.controller.confirmRemoval) {
            view.controller.run(["remove", view.controller.libraryId])
            view.controller.confirmRemoval = false
          } else view.controller.confirmRemoval = true
        }
      }
      OmonkeyButton {
        importance: "secondary"
        text: view.labels.t("cancel")
        focusable: true
        onClicked: { view.controller.libraryId = ""; view.controller.confirmRemoval = false }
      }
    }
  }
  PanelSeparator { Layout.fillWidth: true; visible: !view.editing }
  RowLayout {
    Layout.fillWidth: true
    visible: !view.editing
    OmonkeyButton {
      objectName: "omonkey-import"
      Layout.fillWidth: true
      importance: "primary"
      text: view.labels.t(view.controller.daemonState.importing ? "importing" : "importPack")
      focusable: true
      enabled: !view.controller.controlsBusy && !view.controller.daemonState.busy
      onClicked: view.controller.run(["import"])
    }
    OmonkeyButton {
      Layout.fillWidth: true
      text: view.labels.t("browseShort")
      tooltipText: view.labels.t("browsePacks")
      focusable: true
      onClicked: view.controller.browsePacks()
    }
  }
  Repeater {
    model: view.editing ? [] : Model.available(view.controller.daemonState)
    delegate: OmonkeyButton {
      id: download
      required property var modelData
      Layout.fillWidth: true
      importance: "secondary"
      text: view.labels.t(modelData.upgradeAvailable ? "upgradeNamed" : "downloadNamed").arg(Model.plainLabel(modelData.name))
      focusable: true
      enabled: !view.controller.controlsBusy && !view.controller.daemonState.busy
      onClicked: view.controller.run(["download", modelData.id])
    }
  }
}
