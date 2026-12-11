import QtQuick
import qs.Ui as Ui

Ui.Button {
  id: button
  focusable: true
  Accessible.role: Accessible.Button
  Accessible.name: tooltipText || text
  Accessible.onPressAction: if (enabled) button.clicked()
}
