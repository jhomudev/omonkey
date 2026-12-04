#include "keymap.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <linux/input-event-codes.h>
#include <cmath>

static const QHash<QString, int> &physicalCodes() {
    // Mechvibes uses physical Web KeyboardEvent.code names, not typed characters.
    static const QHash<QString, int> codes = [] {
        QHash<QString, int> result{
            {"Escape", KEY_ESC}, {"Backspace", KEY_BACKSPACE}, {"Tab", KEY_TAB},
            {"Enter", KEY_ENTER}, {"Space", KEY_SPACE}, {"CapsLock", KEY_CAPSLOCK},
            {"ShiftLeft", KEY_LEFTSHIFT}, {"ShiftRight", KEY_RIGHTSHIFT},
            {"ControlLeft", KEY_LEFTCTRL}, {"ControlRight", KEY_RIGHTCTRL},
            {"AltLeft", KEY_LEFTALT}, {"AltRight", KEY_RIGHTALT},
            {"MetaLeft", KEY_LEFTMETA}, {"MetaRight", KEY_RIGHTMETA},
            {"ContextMenu", KEY_COMPOSE}, {"Backquote", KEY_GRAVE},
            {"Minus", KEY_MINUS}, {"Equal", KEY_EQUAL}, {"Backslash", KEY_BACKSLASH},
            {"BracketLeft", KEY_LEFTBRACE}, {"BracketRight", KEY_RIGHTBRACE},
            {"Semicolon", KEY_SEMICOLON}, {"Quote", KEY_APOSTROPHE},
            {"Comma", KEY_COMMA}, {"Period", KEY_DOT}, {"Slash", KEY_SLASH},
            {"ArrowUp", KEY_UP}, {"ArrowDown", KEY_DOWN},
            {"ArrowLeft", KEY_LEFT}, {"ArrowRight", KEY_RIGHT},
            {"Home", KEY_HOME}, {"End", KEY_END}, {"Insert", KEY_INSERT},
            {"Delete", KEY_DELETE}, {"PageUp", KEY_PAGEUP}, {"PageDown", KEY_PAGEDOWN},
            {"PrintScreen", KEY_SYSRQ}, {"ScrollLock", KEY_SCROLLLOCK}, {"Pause", KEY_PAUSE},
            {"NumLock", KEY_NUMLOCK}, {"NumpadAdd", KEY_KPPLUS},
            {"NumpadSubtract", KEY_KPMINUS}, {"NumpadMultiply", KEY_KPASTERISK},
            {"NumpadDivide", KEY_KPSLASH}, {"NumpadDecimal", KEY_KPDOT},
            {"NumpadEnter", KEY_KPENTER}, {"NumpadComma", KEY_KPCOMMA},
            {"IntlBackslash", KEY_102ND}, {"IntlRo", KEY_RO}, {"IntlYen", KEY_YEN}
        };
        const int letters[] = {
            KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I,
            KEY_J, KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R,
            KEY_S, KEY_T, KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z
        };
        const int digits[] = {KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9};
        const int keypad[] = {KEY_KP0, KEY_KP1, KEY_KP2, KEY_KP3, KEY_KP4,
                              KEY_KP5, KEY_KP6, KEY_KP7, KEY_KP8, KEY_KP9};
        for (int i = 0; i < 26; ++i) result.insert("Key" + QString(QChar('A' + i)), letters[i]);
        for (int i = 0; i < 10; ++i) {
            result.insert("Digit" + QString::number(i), digits[i]);
            result.insert("Numpad" + QString::number(i), keypad[i]);
            result.insert("F" + QString::number(i + 1), KEY_F1 + i);
        }
        result.insert("F11", KEY_F11);
        result.insert("F12", KEY_F12);
        return result;
    }();
    return codes;
}

QJsonObject Keymap::codes() {
    QJsonObject result;
    const auto &codes = physicalCodes();
    for (auto it = codes.begin(); it != codes.end(); ++it) result.insert(it.key(), it.value());
    return result;
}

QJsonObject Keymap::fromMechvibes(const QByteArray &config) {
    const auto &codes = physicalCodes();
    const auto definitions = QJsonDocument::fromJson(config).object()["definitions"].toObject();
    if (definitions.isEmpty() || definitions.size() > 256) return {};
    QJsonObject mapping;
    for (auto it = definitions.begin(); it != definitions.end(); ++it) {
        if (!codes.contains(it.key())) continue;
        const auto timings = it.value().toObject()["timing"].toArray();
        if (timings.isEmpty()) return {};
        if (timings.size() > 2) return {};
        QJsonArray segments;
        for (const auto &timing : timings) {
            const auto pair = timing.toArray();
            if (pair.size() != 2 || !pair[0].isDouble() || !pair[1].isDouble()) return {};
            const double start = pair[0].toDouble(), end = pair[1].toDouble();
            if (!std::isfinite(start) || !std::isfinite(end) || start < 0 || end <= start
                || end > 120000 || end - start > 1000) return {};
            const auto offset = qint64(std::llround(start * 48));
            const auto length = qint64(std::llround(end * 48)) - offset;
            if (length < 1) return {};
            segments.append(offset);
            segments.append(length);
        }
        mapping.insert(QString::number(codes[it.key()]), segments);
    }
    return mapping.contains(QString::number(KEY_A)) ? mapping : QJsonObject();
}
