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
    void previewDoesNotCaptureOrChangeSelection() {
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Unlocked);
        Engine engine(temporary.path(), nullptr, &session);
        QVERIFY(engine.command({"volume", "0"})["ok"].toBool());
        const auto selected = engine.status()["selected"].toString();
        auto state = engine.command({"preview", "cherrymx-blue-abs"});
        QVERIFY2(state["ok"].toBool(), qPrintable(state["error"].toString()));
        QTRY_VERIFY(engine.status()["previewReady"].toBool());
        QCOMPARE(engine.status()["selected"].toString(), selected);
        QVERIFY(!engine.status()["enabled"].toBool());
        QCOMPARE(openKeyboards(), 0);
        session.setState(SessionLock::Locked);
        QVERIFY(!engine.status()["previewActive"].toBool());
        QVERIFY(!engine.status()["previewReady"].toBool());
        QVERIFY(!engine.command({"preview", selected})["ok"].toBool());
        QCOMPARE(openKeyboards(), 0);
    }
    void absentKeyboardDoesNotCaptureOthers() {
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Unlocked);
        Engine engine(temporary.path(), nullptr, &session);
        engine.command({"volume", "0"});
        QVERIFY(engine.command({"keyboard", "by-id/omonkey-test-absent-event-kbd"})["ok"].toBool());
        engine.command({"on"});
        QVERIFY(engine.status()["enabled"].toBool());
        QTRY_VERIFY(engine.status()["ready"].toBool());
        QVERIFY(!engine.status()["captureActive"].toBool());
        QCOMPARE(openKeyboards(), 0);
        session.setState(SessionLock::Locked);
        QVERIFY(!engine.status()["ready"].toBool());
        QCOMPARE(openKeyboards(), 0);
    }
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
