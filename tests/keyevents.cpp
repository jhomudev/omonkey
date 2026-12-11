// Test-only event bridge: deliver real auto-repeat events through Qt Quick key handling.
#include <QCoreApplication>
#include <QKeyEvent>
#include <QQmlExtensionPlugin>
#include <QQuickItem>
#include <QtQml>

class KeyEvents : public QObject {
    Q_OBJECT
public:
    Q_INVOKABLE void send(QQuickItem *item, int key, bool pressed, bool repeat = false) {
        item->forceActiveFocus();
        QKeyEvent event(pressed ? QEvent::KeyPress : QEvent::KeyRelease,
                        key, Qt::NoModifier, QString(), repeat);
        QCoreApplication::sendEvent(item, &event);
    }
};

class EventPlugin : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:
    void registerTypes(const char *uri) override {
        qmlRegisterType<KeyEvents>(uri, 1, 0, "KeyEvents");
    }
};

#include "keyevents.moc"
