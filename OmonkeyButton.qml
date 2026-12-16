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
  readonly property color primaryFill: Qt.lighter(actionColor, enabled && hot ? 1.12 : 1.0)
  accent: actionColor
  background: importance === "primary" ? actionColor
    : importance === "secondary" ? Commons.Util.alpha(Commons.Color.popups.text, 0.07) : "transparent"
  foreground: importance === "primary" ? Model.accentInk(primaryFill.r, primaryFill.g, primaryFill.b)
    : destructive ? Commons.Color.urgent : Commons.Color.popups.text
  bordered: importance === "secondary"
  verticalPadding: importance === "primary" ? Style.space(10) : Style.spacing.controlPaddingY
  opacity: enabled ? 1 : 0.5
  // Block input immediately, but don't flash every button for short commands.
  Behavior on opacity {
    enabled: targetValue < 1
    SequentialAnimation {
      PauseAnimation { duration: 150 }
      PropertyAction {}
    }
  }
  // Filled actions must not inherit the native transparent hover fill.
  states: State {
    name: "filled"
    when: button.importance === "primary"
    PropertyChanges { button.color: button.primaryFill }
  }
  focusable: true
  // Consume activation before the inherited handlers; held keys must not confirm removal.
  Keys.forwardTo: [activationKeys]
  Item {
    id: activationKeys
    Keys.onReturnPressed: event => { if (button.enabled && button.focusable && !event.isAutoRepeat) button.clicked() }
    Keys.onEnterPressed: event => { if (button.enabled && button.focusable && !event.isAutoRepeat) button.clicked() }
    Keys.onSpacePressed: event => { if (button.enabled && button.focusable && !event.isAutoRepeat) button.clicked() }
  }
  Accessible.role: Accessible.Button
  Accessible.name: tooltipText || text
  Accessible.onPressAction: if (enabled) button.clicked()
}
