import QtQuick
import qs.Commons
import qs.Commons as Commons
import qs.Ui as Ui
import "Model.js" as Model

Ui.Button {
  id: button
  property string importance: "quiet"
  property bool destructive: false
  readonly property color actionColor: destructive ? Commons.Color.urgent : Commons.Color.accent
  readonly property bool restingPrimary: importance === "primary" && !hot && !activeFocus && !selected
  accent: actionColor
  background: importance === "primary" ? actionColor
    : importance === "secondary" ? Commons.Util.alpha(Commons.Color.popups.text, 0.07) : "transparent"
  foreground: restingPrimary ? Model.accentInk(actionColor.r, actionColor.g, actionColor.b)
    : destructive ? Commons.Color.urgent : Commons.Color.popups.text
  bordered: importance === "secondary"
  verticalPadding: importance === "primary" ? Style.space(10) : Style.spacing.controlPaddingY
  opacity: enabled ? 1 : 0.5
  focusable: true
  Accessible.role: Accessible.Button
  Accessible.name: tooltipText || text
  Accessible.onPressAction: if (enabled) button.clicked()
}
