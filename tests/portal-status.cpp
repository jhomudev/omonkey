#include "../src/engine.h"
#include <QDBusConnection>
#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QTemporaryDir>
#include <QtTest>

static const QString service = "org.freedesktop.portal.Desktop";
static const QString desktop = "/org/freedesktop/portal/desktop";

class Chooser : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.FileChooser")
public:
    QStringList paths;
public slots:
    QDBusObjectPath OpenFile(QString, QString, QVariantMap options) {
        QString sender = message().service().mid(1).replace('.', '_');
        paths << desktop + "/request/" + sender + "/" + options["handle_token"].toString();
        return QDBusObjectPath(paths.last());
    }
};

class PortalStatus : public QObject {
    Q_OBJECT
private slots:
    void ownerLossAndRetry() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, "fake-chooser");
        Chooser chooser;
        QVERIFY(bus.registerObject(desktop, &chooser, QDBusConnection::ExportAllSlots));
        QVERIFY(bus.registerService(service));
        SessionLock unknown(nullptr, false);
        Engine engine(dir.path(), nullptr, &unknown);
        engine.command({"on"}); // unknown lock: global health is degraded, no capture
        const auto first = engine.command({"import"});
        QVERIFY(first["importing"].toBool());
        QTRY_COMPARE(chooser.paths.size(), 1);
        QVERIFY(bus.unregisterService(service));
        QTRY_VERIFY(!engine.status()["busy"].toBool());
        const auto lost = engine.command({"import-status", first["importId"].toString()});
        QCOMPARE(lost["ok"].toBool(), false);
        QCOMPARE(lost["error"].toString(), QString("The desktop portal is unavailable."));
        QVERIFY(bus.registerService(service));
        const auto next = engine.command({"import"});
        QVERIFY(next["ok"].toBool());
        QVERIFY(!engine.status()["ok"].toBool());
        const auto rejected = engine.command({"import", dir.filePath("missing")});
        QCOMPARE(rejected["ok"].toBool(), false);
        QCOMPARE(rejected["error"].toString(), QString("Another sound operation is already in progress."));
        QVERIFY(engine.status()["importing"].toBool());
        QTRY_COMPARE(chooser.paths.size(), 2);
        auto respond = [&](int index) {
            auto msg = QDBusMessage::createSignal(chooser.paths[index],
                "org.freedesktop.portal.Request", "Response");
            msg << uint(index == 0 ? 2 : 1) << QVariantMap{};
            return bus.send(msg);
        };
        QVERIFY(respond(0));
        QVERIFY(respond(1));
        QTRY_VERIFY(!engine.status()["busy"].toBool());
        const auto done = engine.command({"import-status", next["importId"].toString()});
        QVERIFY(done["ok"].toBool()); // chooser cancellation is not a conversion failure
        QCOMPARE(engine.command({"import", dir.filePath("missing")})["error"].toString(),
                 QString("The selected pack was not found."));
        QVERIFY(!engine.status()["busy"].toBool());
        QVERIFY(engine.command({"import-status", next["importId"].toString()})["ok"].toBool());
        QCOMPARE(engine.command({"import-status", first["importId"].toString()})["error"], lost["error"]);
    }
};
QTEST_GUILESS_MAIN(PortalStatus)
#include "portal-status.moc"
