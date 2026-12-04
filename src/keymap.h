#pragma once

#include <QByteArray>
#include <QJsonObject>

namespace Keymap {
QJsonObject codes();
QJsonObject fromMechvibes(const QByteArray &config);
}
