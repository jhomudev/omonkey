#include "../src/engine.h"
#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>
#include "lockserver.h"

class RuntimeLockTests : public QObject {
    Q_OBJECT
    int openKeyboards() {
        int count = 0;
        for (const auto &name : QDir("/proc/self/fd").entryList(QDir::Files | QDir::System))
            count += QFileInfo("/proc/self/fd/" + name).symLinkTarget().startsWith("/dev/input/");
        return count;
    }
private slots:
    void closesAndResumesCapture() {
        // Use the real audio server/input permissions, but never lock the real desktop.
        const auto runtime = qgetenv("XDG_RUNTIME_DIR");
        if (qEnvironmentVariableIsEmpty("PULSE_SERVER"))
            qputenv("PULSE_SERVER", "unix:" + runtime + "/pulse/native");
        QTemporaryDir temporary;
        WaylandTestEnvironment environment(temporary.path().toUtf8());
        LockServer compositor(false);
        Engine engine(temporary.path());
        auto *monitor = engine.findChild<SessionLock *>();
        QVERIFY(monitor);
        QTRY_COMPARE(monitor->state(), SessionLock::Unlocked);
        auto state = engine.command({"on"});
        QVERIFY2(state["ok"].toBool(), qPrintable(state["error"].toString()));
        QTRY_VERIFY(engine.status()["ready"].toBool());
        QVERIFY(engine.status()["captureActive"].toBool());
        QVERIFY(openKeyboards() > 0);

        compositor.send('L');
        QTRY_VERIFY(engine.status()["paused"].toBool());
        QVERIFY(engine.status()["enabled"].toBool());
        QVERIFY(!engine.status()["captureActive"].toBool());
        QVERIFY(!engine.status()["ready"].toBool());
        QCOMPARE(openKeyboards(), 0);

        compositor.send('U');
        QTRY_VERIFY(engine.status()["captureActive"].toBool());
        QTRY_VERIFY(engine.status()["ready"].toBool());
        QVERIFY(openKeyboards() > 0);
        QVERIFY(engine.command({"off"})["ok"].toBool());
        compositor.send('L');
        QTRY_COMPARE(monitor->state(), SessionLock::Locked);
        compositor.send('U');
        QTRY_COMPARE(monitor->state(), SessionLock::Unlocked);
        QVERIFY(!engine.status()["enabled"].toBool());
        QCOMPARE(openKeyboards(), 0);

        QVERIFY(engine.command({"on"})["ok"].toBool());
        QTRY_VERIFY(engine.status()["ready"].toBool());
        compositor.send('D');
        QTRY_COMPARE(monitor->state(), SessionLock::Unknown);
        QVERIFY(!engine.status()["captureActive"].toBool());
        QCOMPARE(openKeyboards(), 0);
    }
};

QTEST_GUILESS_MAIN(RuntimeLockTests)
#include "runtime-lock.moc"
