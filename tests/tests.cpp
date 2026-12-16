#include "../src/engine.h"
#include "../src/keymap.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <QtEndian>
#include <linux/input.h>
#include <libevdev/libevdev.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <cerrno>
#include "lockserver.h"

class SimulatedOutput final : public Audio {
public:
    bool start(const QString &path, const QJsonObject &) override {
        ++attempts;
        sound = path;
        playing = false;
        connected = available;
        failed = !available;
        return connected;
    }
    void stop() override { connected = playing = failed = false; }
    bool ready() const override { return playing; }
    bool active() const override { return connected; }
    bool outputFailed() const override { return failed; }
    QString error() const override { return failed ? "Output disconnected" : QString(); }
    void change(bool up) {
        available = playing = up;
        failed = !up;
        emit healthChanged();
    }
    bool available = true, connected = false, playing = false, failed = false;
    int attempts = 0;
    QString sound;
};

class OmonkeyTests : public QObject {
    Q_OBJECT
    // The notifier owns an inert descriptor; libevdev is never bound to input.
    static int attachSynthetic(Keyboard &keyboard) {
        const int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
        if (fd < 0) return -1;
        auto *device = libevdev_new();
        if (!device) { ::close(fd); return -1; }
        keyboard.attachDevice(keyboard.inputRoot + "/event0", fd, device);
        return fd;
    }
    static void supplyPressAndRelease(Keyboard &keyboard, int &reads) {
        keyboard.readEvent = [&reads](libevdev *, unsigned, input_event *event) {
            ++reads;
            event->type = EV_KEY;
            event->code = KEY_A;
            event->value = reads == 1;
            return reads <= 2 ? 0 : -EAGAIN;
        };
    }
private slots:
    void playbackRecovery_data() {
        QTest::addColumn<int>("pause");
        QTest::newRow("off") << -1;
        QTest::newRow("locked") << int(SessionLock::Locked);
        QTest::newRow("unknown") << int(SessionLock::Unknown);
    }
    void playbackRecovery() {
        QFETCH(int, pause);
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Unlocked);
        auto fake = std::make_unique<SimulatedOutput>();
        auto *output = fake.get();
        Engine engine(temporary.path(), nullptr, &session, std::move(fake));
        auto *keyboard = engine.findChild<Keyboard *>();
        QVERIFY(keyboard);
        // Select a unique nonexistent device, never an actual keyboard.
        const QString id = "by-id/" + QFileInfo(temporary.path()).fileName() + "-event-kbd";
        QVERIFY(engine.command({"keyboard", id})["ok"].toBool());
        QVERIFY(engine.command({"on"})["enabled"].toBool());
        QVERIFY(!keyboard->active);
        output->change(true);
        QTRY_VERIFY(keyboard->active);
        output->change(false);
        QTRY_VERIFY(!keyboard->active);
        QVERIFY(engine.status()["enabled"].toBool());
        QCOMPARE(engine.status()["error"].toString(), QString("Output disconnected"));
        QTRY_COMPARE(output->attempts, 2);
        engine.command({"select", "cherrymx-blue-abs"});
        output->available = true;
        QTRY_COMPARE(output->attempts, 3);
        QCOMPARE(output->sound, QString(":/sounds/cherrymx-blue-abs.wav"));
        QVERIFY(!keyboard->active);
        output->change(true);
        QTRY_VERIFY(keyboard->active);
        QVERIFY(engine.status()["ready"].toBool());
        output->change(false);
        QTRY_VERIFY(!keyboard->active);
        if (pause < 0) engine.command({"off"});
        else session.setState(SessionLock::State(pause));
        output->healthChanged(); // stale notification during a canceled retry
        QTest::qWait(600);
        QCOMPARE(output->attempts, 3);
        QVERIFY(!keyboard->active);
        QCOMPARE(engine.status()["enabled"].toBool(), pause >= 0);
        if (pause >= 0) {
            output->available = true;
            session.setState(SessionLock::Unlocked);
            QCOMPARE(output->attempts, 4);
            QVERIFY(!keyboard->active);
            output->change(true);
            QTRY_VERIFY(keyboard->active);
        }
    }
    void invalidAudioServerDiagnostic() {
        const auto saved = qgetenv("PULSE_SERVER");
        QTemporaryDir socketDir;
        qputenv("PULSE_SERVER", "unix:" + socketDir.filePath("missing.sock").toUtf8());
        Audio audio;
        const bool started = audio.start(":/sounds/cherrymx-blue-abs.wav", QJsonObject{{"30", QJsonArray{0, 2}}});
        if (saved.isNull()) qunsetenv("PULSE_SERVER"); else qputenv("PULSE_SERVER", saved);
        QVERIFY(!started);
        QCOMPARE(audio.error(), QString("Audio output failed: %1. Check PipeWire/PulseAudio and toggle Omonkey off/on.").arg(pa_strerror(PA_ERR_CONNECTIONREFUSED)));
    }
    void stalePlaybackReadyAndConnectionTimeout() {
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Unlocked);
        auto fake = std::make_unique<SimulatedOutput>();
        auto *output = fake.get();
        Engine engine(temporary.path(), nullptr, &session, std::move(fake));
        auto *keyboard = engine.findChild<Keyboard *>();
        QVERIFY(keyboard);
        const QString id = "by-id/" + QFileInfo(temporary.path()).fileName() + "-event-kbd";
        QVERIFY(engine.command({"keyboard", id})["ok"].toBool());
        QVERIFY(engine.command({"toggle"})["enabled"].toBool());
        output->change(true);
        QVERIFY(engine.command({"select", "cherrymx-blue-abs"})["ok"].toBool());
        QCoreApplication::sendPostedEvents(&engine, QEvent::MetaCall);
        QVERIFY(!keyboard->active);
        QCOMPARE(output->attempts, 2);
        QTRY_COMPARE_WITH_TIMEOUT(output->attempts, 3, 5000);
        QVERIFY(!keyboard->active);
        QCOMPARE(engine.status()["error"].toString(), QString("Audio connection timed out. Check PipeWire and try again."));
        output->change(true);
        QTRY_VERIFY(keyboard->active);
        QVERIFY(engine.command({"off"})["ok"].toBool());
        QVERIFY(!keyboard->active);
    }
    void releasePreferencePersists() {
        QTemporaryDir temporary;
        {
            Engine engine(temporary.path());
            QVERIFY(engine.status()["releaseEnabled"].toBool());
            QVERIFY(engine.status()["releaseSounds"].toBool());
            QVERIFY(engine.command({"release-sounds", "off"})["ok"].toBool());
            QVERIFY(!engine.status()["releaseEnabled"].toBool());
            QVERIFY(!engine.command({"release-sounds", "invalid"})["ok"].toBool());
            QCOMPARE(engine.status()["keyboards"].toInt(), 0);
            QVERIFY(!engine.status()["enabled"].toBool());
        }
        Engine restored(temporary.path());
        QVERIFY(!restored.status()["releaseEnabled"].toBool());
        QVERIFY(restored.command({"select", "cherrymx-blue-abs"})["ok"].toBool());
        QVERIFY(!restored.status()["releaseEnabled"].toBool());
        QVERIFY(restored.command({"release-sounds", "on"})["ok"].toBool());
        QVERIFY(restored.status()["releaseEnabled"].toBool());
    }
    void releaseSaveFailureRollsBack() {
        QTemporaryDir temporary;
        QFile blocker(temporary.filePath("not-directory"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Engine engine(blocker.fileName());
        QVERIFY(!engine.command({"release-sounds", "off"})["ok"].toBool());
        QVERIFY(engine.status()["releaseEnabled"].toBool());
    }
    void favoriteRestoreIsBounded() {
        QTemporaryDir temporary;
        QJsonArray ids;
        for (int i = 0; i < 33; ++i) {
            const auto id = "custom-favorite-" + QString::number(i);
            const auto base = temporary.filePath("sounds/" + id);
            QVERIFY(QDir().mkpath(base));
            for (const auto &name : {"sound.wav", "keys.json", "pack.json"}) {
                QFile file(base + "/" + name);
                QVERIFY(file.open(QIODevice::WriteOnly));
            }
            ids.append(id);
        }
        ids.prepend(ids.first());
        ids.prepend("../invalid");
        QFile state(temporary.filePath("state.json"));
        QVERIFY(state.open(QIODevice::WriteOnly));
        state.write(QJsonDocument(QJsonObject{{"favorites", ids}}).toJson(QJsonDocument::Compact));
        state.close();
        Engine engine(temporary.path());
        QCOMPARE(engine.status()["favorites"].toArray().size(), 32);
        QVERIFY(!engine.command({"favorite", "eg-oreo", "on"})["ok"].toBool());
        QVERIFY(engine.command({"favorite", "custom-favorite-0", "off"})["ok"].toBool());
        QVERIFY(engine.command({"favorite", "eg-oreo", "on"})["ok"].toBool());
    }
    void favoritePersistenceAndValidation() {
        QTemporaryDir temporary;
        {
            Engine engine(temporary.path());
            QVERIFY(engine.command({"favorite", "eg-oreo", "on"})["ok"].toBool());
            QVERIFY(engine.command({"favorite", "eg-oreo", "on"})["ok"].toBool());
            QCOMPARE(engine.status()["favorites"].toArray().size(), 1);
            QVERIFY(!engine.command({"favorite", "../bad", "on"})["ok"].toBool());
            QVERIFY(!engine.command({"favorite", "eg-oreo", "maybe"})["ok"].toBool());
            QCOMPARE(engine.status()["selected"].toString(), QString("eg-oreo"));
            QCOMPARE(engine.status()["keyboards"].toInt(), 0);
        }
        Engine restored(temporary.path());
        QCOMPARE(restored.status()["favorites"].toArray().first().toString(), QString("eg-oreo"));
        QVERIFY(restored.command({"favorite", "eg-oreo", "off"})["ok"].toBool());
        QVERIFY(restored.status()["favorites"].toArray().isEmpty());
    }
    void favoriteSaveFailureRollsBack() {
        QTemporaryDir temporary;
        QFile blocker(temporary.filePath("not-directory"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        Engine engine(blocker.fileName());
        QVERIFY(!engine.command({"favorite", "eg-oreo", "on"})["ok"].toBool());
        QVERIFY(engine.status()["favorites"].toArray().isEmpty());
    }
    void staleKeyboardRescan_data() {
        QTest::addColumn<bool>("restart");
        QTest::newRow("stopped") << false;
        QTest::newRow("restarted") << true;
    }
    void staleKeyboardRescan() {
        QFETCH(bool, restart);
        QTemporaryDir input;
        QVERIFY(input.isValid());
        Keyboard keyboard(nullptr, input.path());
        const QString selection = "by-id/usb-missing-event-kbd";
        const QString waiting = "Waiting for the selected keyboard. No other keyboard is captured.";
        keyboard.select(selection);
        QVERIFY(keyboard.start());
        QCOMPARE(keyboard.error(), waiting);
        keyboard.queueScan();
        keyboard.stop();
        if (restart) QVERIFY(keyboard.start());

        QSignalSpy changed(&keyboard, &Keyboard::changed);
        QSignalSpy pressed(&keyboard, &Keyboard::pressed);
        QSignalSpy released(&keyboard, &Keyboard::released);
        QCoreApplication::sendPostedEvents(&keyboard, QEvent::MetaCall);
        QCOMPARE(changed.count(), 0);
        QCOMPARE(pressed.count(), 0);
        QCOMPARE(released.count(), 0);
        QCOMPARE(keyboard.count(), 0);
        QCOMPARE(keyboard.selection(), selection);
        QCOMPARE(keyboard.error(), waiting);
        if (restart) {
            keyboard.queueScan();
            QCoreApplication::sendPostedEvents(&keyboard, QEvent::MetaCall);
            QCOMPARE(changed.count(), 1);
            QCOMPARE(keyboard.count(), 0);
            QCOMPARE(keyboard.error(), waiting);
        }
    }
    void queuedDrainIgnoresRetiredDevice_data() {
        QTest::addColumn<bool>("replace");
        QTest::newRow("current-continuation") << false;
        QTest::newRow("retired-continuation") << true;
    }
    void queuedDrainIgnoresRetiredDevice() {
        QFETCH(bool, replace);
        QTemporaryDir input;
        QVERIFY(input.isValid());
        Keyboard keyboard(nullptr, input.path());
        keyboard.select("by-id/synthetic-event-kbd");
        QVERIFY(keyboard.start());
        const int fd = attachSynthetic(keyboard);
        QVERIFY(fd >= 0);
        QSignalSpy pressed(&keyboard, &Keyboard::pressed), released(&keyboard, &Keyboard::released);
        int reads = 0;
        // Sync completion queues the production continuation for the original id.
        keyboard.readEvent = [&](libevdev *, unsigned, input_event *) {
            return ++reads == 1 ? int(LIBEVDEV_READ_STATUS_SYNC) : -EAGAIN;
        };
        keyboard.drain(keyboard.devices.front().id);
        QCOMPARE(reads, 2);
        if (replace) {
            keyboard.scan(keyboard.generation); // missing synthetic path retires this identity
            QCOMPARE(keyboard.count(), 0);
            QCOMPARE(attachSynthetic(keyboard), fd);
        }
        reads = 0;
        supplyPressAndRelease(keyboard, reads);
        QCoreApplication::sendPostedEvents(&keyboard, QEvent::MetaCall);
        if (replace) {
            QCOMPARE(reads, 0);
            QCOMPARE(pressed.count(), 0);
            QCOMPARE(released.count(), 0);
            keyboard.drain(keyboard.devices.front().id);
        }
        QCOMPARE(reads, 3);
        QCOMPARE(pressed.count(), 1);
        QCOMPARE(released.count(), 1);
        QCOMPARE(pressed.first().first().toUInt(), unsigned(KEY_A));
        QCOMPARE(released.first().first().toUInt(), unsigned(KEY_A));
    }
    void stopDuringFirstKeySignal() {
        QTemporaryDir input;
        QVERIFY(input.isValid());
        Keyboard keyboard(nullptr, input.path());
        keyboard.select("by-id/synthetic-event-kbd");
        QVERIFY(keyboard.start());
        QVERIFY(attachSynthetic(keyboard) >= 0);
        int reads = 0;
        supplyPressAndRelease(keyboard, reads);
        QSignalSpy pressed(&keyboard, &Keyboard::pressed), released(&keyboard, &Keyboard::released);
        connect(&keyboard, &Keyboard::pressed, &keyboard, &Keyboard::stop, Qt::DirectConnection);
        keyboard.drain(keyboard.devices.front().id);
        QCoreApplication::sendPostedEvents(&keyboard, QEvent::MetaCall);
        QCOMPARE(keyboard.count(), 0);
        QCOMPARE(reads, 1);
        QCOMPARE(pressed.count(), 1);
        QCOMPARE(pressed.first().first().toUInt(), unsigned(KEY_A));
        QCOMPARE(released.count(), 0);
    }
    void packChangeAfterLastKeyboardUnplugged() {
        QTemporaryDir settings, input;
        QVERIFY(settings.isValid() && input.isValid());
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Locked);
        auto fake = std::make_unique<SimulatedOutput>();
        auto *output = fake.get();
        Engine engine(settings.path(), nullptr, &session, std::move(fake));
        auto *keyboard = engine.findChild<Keyboard *>();
        QVERIFY(keyboard);
        keyboard->inputRoot = input.path();
        QVERIFY(engine.command({"on"})["enabled"].toBool());
        session.setState(SessionLock::Unlocked);
        QFile device(input.filePath("event0"));
        QVERIFY(device.open(QIODevice::WriteOnly));
        device.close();
        QVERIFY(attachSynthetic(*keyboard) >= 0);
        output->change(true);
        QTRY_VERIFY(engine.status()["captureActive"].toBool());
        QVERIFY(device.remove());
        QTRY_COMPARE(keyboard->count(), 0);

        QVERIFY(engine.command({"select", "cherrymx-blue-abs"})["ok"].toBool());
        QVERIFY(keyboard->watcher.directories().isEmpty());
        QCOMPARE(output->sound, QString(":/sounds/cherrymx-blue-abs.wav"));
        output->change(true);
        QCoreApplication::sendPostedEvents(&engine, QEvent::MetaCall);
        QVERIFY(engine.status()["enabled"].toBool());
        QVERIFY(!engine.status()["captureActive"].toBool());
        QVERIFY(keyboard->watcher.directories().contains(input.path()));
        session.setState(SessionLock::Locked);
        QVERIFY(keyboard->watcher.directories().isEmpty());
        Engine restored(settings.path(), nullptr, &session);
        QVERIFY(restored.status()["enabled"].toBool());
    }
    void asyncAudioWithoutKeyboard() {
        QTemporaryDir settings, input;
        QVERIFY(settings.isValid() && input.isValid());
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Unlocked);
        auto fake = std::make_unique<SimulatedOutput>();
        auto *output = fake.get();
        Engine engine(settings.path(), nullptr, &session, std::move(fake));
        auto *keyboard = engine.findChild<Keyboard *>();
        QVERIFY(keyboard);
        keyboard->inputRoot = input.path();
        QVERIFY(engine.command({"off"})["ok"].toBool());
        const auto result = engine.command({"on"});
        QVERIFY(!result["ok"].toBool());
        QCOMPARE(result["error"].toString(), QString("No readable keyboard found. Connect a keyboard and try again."));
        QVERIFY(!result["enabled"].toBool());
        QVERIFY(!keyboard->active);
        QCOMPARE(output->attempts, 1);
        output->change(true);
        QCoreApplication::sendPostedEvents(&engine, QEvent::MetaCall);
        QVERIFY(!engine.status()["enabled"].toBool());
        QVERIFY(!keyboard->active);
        session.setState(SessionLock::Locked);
        Engine restored(settings.path(), nullptr, &session);
        QVERIFY(!restored.status()["enabled"].toBool());
    }
    void keyboardAllWithoutDevicesFailsClosed() {
        QTemporaryDir input;
        QVERIFY(input.isValid());
        Keyboard keyboard(nullptr, input.path());
        QVERIFY(!keyboard.start());
        QCOMPARE(keyboard.count(), 0);
        QCOMPARE(keyboard.error(), QString("No readable keyboard found. Connect a keyboard and try again."));
    }
    void keyboardIdentityAndDiscovery() {
        QVERIFY(Keyboard::validSelection("all"));
        QVERIFY(Keyboard::validSelection("by-id/usb-example-event-kbd"));
        QVERIFY(Keyboard::validSelection("by-path/platform-i8042-serio-0-event-kbd"));
        for (const auto &id : {"", "/dev/input/event0", "by-id/../event0",
                               "by-id/a\n-event-kbd", "by-id/../../a-event-kbd"})
            QVERIFY(!Keyboard::validSelection(id));
        QTemporaryDir temporary;
        const auto input = temporary.filePath("input");
        const auto sys = temporary.filePath("sys");
        QVERIFY(QDir().mkpath(input + "/by-id"));
        QVERIFY(QDir().mkpath(input + "/by-path"));
        QVERIFY(QDir().mkpath(sys + "/event7/device/capabilities"));
        QFile keys(sys + "/event7/device/capabilities/key");
        QVERIFY(keys.open(QIODevice::WriteOnly));
        keys.write("70000 0 0 0 0\n"); // Mouse buttons, despite the keyboard alias.
        keys.close();
        QFile event(input + "/event7");
        QVERIFY(event.open(QIODevice::WriteOnly));
        event.close();
        QFile name(sys + "/event7/device/name");
        QVERIFY(name.open(QIODevice::WriteOnly));
        name.write("<img src=x> Keyboard\n");
        name.close();
        const QString id = "by-id/usb-example-event-kbd";
        QVERIFY(QFile::link(event.fileName(), input + "/" + id));
        QVERIFY(QFile::link(event.fileName(), input + "/by-path/example-event-kbd"));
        QCOMPARE(Keyboard::devicePath(id, input), event.fileName());
        QVERIFY(Keyboard::available(input, sys).isEmpty());
        QVERIFY(keys.open(QIODevice::WriteOnly));
        keys.write("1 50000000\n"); // KEY_A and KEY_ENTER in the low word.
        keys.close();
        const auto devices = Keyboard::available(input, sys);
        QCOMPARE(devices.size(), 1);
        QCOMPARE(devices.first().toObject()["id"].toString(), id);
        QCOMPARE(devices.first().toObject()["name"].toString(), QString("<img src=x> Keyboard"));
        QVERIFY(QFile::remove(input + "/" + id));
        QVERIFY(Keyboard::devicePath(id, input).isEmpty());
        QFile outside(temporary.filePath("event8"));
        QVERIFY(outside.open(QIODevice::WriteOnly));
        outside.close();
        QVERIFY(QFile::link(outside.fileName(), input + "/" + id));
        QVERIFY(Keyboard::devicePath(id, input).isEmpty());
    }
    void keyboardPreferencePersistsWhileLocked() {
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Locked);
        const QString id = "by-id/usb-missing-event-kbd";
        {
            Engine engine(temporary.path(), nullptr, &session);
            QVERIFY(engine.command({"keyboard", id})["ok"].toBool());
            QVERIFY(!engine.status()["captureActive"].toBool());
            QVERIFY(engine.command({"on"})["ok"].toBool());
            QVERIFY(!engine.command({"keyboard", "../../event0"})["ok"].toBool());
            QCOMPARE(engine.status()["keyboardSelection"].toString(), id);
        }
        Engine restored(temporary.path(), nullptr, &session);
        QCOMPARE(restored.status()["keyboardSelection"].toString(), id);
        QVERIFY(restored.status()["enabled"].toBool());
        QCOMPARE(restored.status()["keyboards"].toInt(), 0);
        QVERIFY(restored.command({"keyboard", "all"})["ok"].toBool());
    }
    void malformedKeyboardPreferenceFailsClosed() {
        QTemporaryDir temporary;
        QFile state(temporary.filePath("state.json"));
        QVERIFY(state.open(QIODevice::WriteOnly));
        state.write(R"({"enabled":false,"keyboard":42})");
        state.close();
        Engine engine(temporary.path());
        QVERIFY(engine.status()["keyboardSelection"].toString() != "all");
        QCOMPARE(engine.status()["keyboards"].toInt(), 0);
    }
    void importedPackManagement() {
        QTemporaryDir temporary;
        const QString id = "custom-aaaaaaaaaaaaaaaaaaaaaaaa";
        const auto base = temporary.filePath(id);
        QVERIFY(QDir().mkpath(base));
        QVERIFY(QFile::copy(":/sounds/eg-oreo.wav", base + "/sound.wav"));
        for (const auto &name : {"keys.json", "pack.json"}) {
            QFile file(base + "/" + name);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(name == QString("pack.json") ? R"({"name":"Original"})" : "{}");
        }
        Packs packs(temporary.path());
        QVERIFY(!packs.rename("eg-oreo", "No").isEmpty());
        QVERIFY(!packs.remove("eg-oreo").isEmpty());
        for (const auto &name : {"", "   ", "bad\nname"})
            QVERIFY(!packs.rename(id, name).isEmpty());
        QVERIFY(!packs.rename(id, QString(81, 'a')).isEmpty());
        QVERIFY(packs.rename(id, "Renamed <pack>").isEmpty());
        Packs restored(temporary.path());
        QCOMPARE(restored.list().last().toObject()["name"].toString(), QString("Renamed <pack>"));
        QFile metadata(base + "/pack.json");
        QVERIFY(metadata.open(QIODevice::ReadOnly));
        QCOMPARE(metadata.readAll(), QByteArray(R"({"name":"Original"})"));
        metadata.close();
        QFile extra(base + "/keep.txt");
        QVERIFY(extra.open(QIODevice::WriteOnly));
        extra.close();
        QVERIFY(!packs.remove(id).isEmpty());
        QVERIFY(extra.remove());
        QVERIFY(QFile::rename(base + "/sound.wav", temporary.filePath("external.wav")));
        QVERIFY(QFile::link(temporary.filePath("external.wav"), base + "/sound.wav"));
        QVERIFY(!packs.remove(id).isEmpty());
        QVERIFY(QFile::exists(temporary.filePath("external.wav")));
        QVERIFY(QFile::remove(base + "/sound.wav"));
        QVERIFY(QFile::rename(temporary.filePath("external.wav"), base + "/sound.wav"));
        QVERIFY(packs.remove(id).isEmpty());
        QVERIFY(!QFileInfo::exists(base));
    }
    void lockWireProtocol() {
        QTemporaryDir temporary;
        WaylandTestEnvironment environment(temporary.path().toUtf8());
        LockServer server(false);
        SessionLock session;
        QCOMPARE(session.state(), SessionLock::Unknown);
        QTRY_COMPARE(session.state(), SessionLock::Unlocked);
        server.send('L');
        QTRY_COMPARE(session.state(), SessionLock::Locked);
        server.send('U');
        QTRY_COMPARE(session.state(), SessionLock::Unlocked);
        server.send('D');
        QTRY_COMPARE(session.state(), SessionLock::Unknown);
    }
    void startupWhileLocked() {
        QTemporaryDir temporary;
        WaylandTestEnvironment environment(temporary.path().toUtf8());
        LockServer server(true);
        SessionLock session;
        QTRY_COMPARE(session.state(), SessionLock::Locked);
    }
    void removedNotifierStaysPaused() {
        QTemporaryDir temporary;
        WaylandTestEnvironment environment(temporary.path().toUtf8());
        LockServer server(true);
        SessionLock session;
        QTRY_COMPARE(session.state(), SessionLock::Locked);
        int unsafeUnlocks = 0;
        connect(&session, &SessionLock::changed, this, [&] {
            if (session.state() == SessionLock::Unlocked) ++unsafeUnlocks;
        });
        server.send('R');
        QTRY_COMPARE(session.state(), SessionLock::Unknown);
        QCOMPARE(unsafeUnlocks, 0);
    }
    void pausedPreferenceAndPreview() {
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        session.setState(SessionLock::Locked);
        {
            Engine engine(temporary.path(), nullptr, &session);
            auto state = engine.command({"on"});
            QVERIFY(state["enabled"].toBool());
            QVERIFY(state["paused"].toBool());
            QVERIFY(!state["captureActive"].toBool());
            QCOMPARE(state["keyboards"].toInt(), 0);
            QVERIFY(!engine.command({"preview"})["ok"].toBool());
            QVERIFY(!engine.status()["ready"].toBool());
            QVERIFY(engine.command({"select", "cherrymx-blue-abs"})["ok"].toBool());
            QVERIFY(!engine.status()["ready"].toBool());
        }
        Engine restored(temporary.path(), nullptr, &session);
        QVERIFY(restored.status()["enabled"].toBool());
        QVERIFY(restored.status()["paused"].toBool());
        QVERIFY(restored.command({"off"})["ok"].toBool());
        session.setState(SessionLock::Unlocked);
        QVERIFY(!restored.status()["enabled"].toBool());
        QVERIFY(!restored.status()["captureActive"].toBool());
    }
    void unknownLockStateFailsClosed() {
        QTemporaryDir temporary;
        SessionLock session(nullptr, false);
        Engine engine(temporary.path(), nullptr, &session);
        auto state = engine.command({"on"});
        QVERIFY(state["enabled"].toBool());
        QVERIFY(state["paused"].toBool());
        QVERIFY(!state["ok"].toBool());
        QVERIFY(!state["captureActive"].toBool());
        QCOMPARE(state["keyboards"].toInt(), 0);
        QVERIFY(!engine.command({"preview"})["ok"].toBool());
    }
    void identifiers() {
        QVERIFY(Packs::validId("eg-crystal-purple"));
        QVERIFY(Packs::validId("soft"));
        for (const auto &bad : {"", "../soft", "/tmp/click", "foo/bar", "foo\n",
                                "<img src=x>", "UPPER", "a;b", "a b"})
            QVERIFY2(!Packs::validId(bad), bad);
        QVERIFY(!Packs::validId(QString(65, 'a')));
    }
    void onlyPhysicalPresses() {
        QVERIFY(Keyboard::isPress(EV_KEY, KEY_A, 1));
        QVERIFY(Keyboard::isPress(EV_KEY, KEY_ENTER, 1));
        QVERIFY(!Keyboard::isPress(EV_KEY, KEY_A, 0));
        QVERIFY(!Keyboard::isPress(EV_KEY, KEY_A, 2));
        QVERIFY(!Keyboard::isPress(EV_KEY, BTN_LEFT, 1));
        QVERIFY(!Keyboard::isPress(EV_SYN, KEY_A, 1));
        QVERIFY(!Keyboard::isPress(EV_KEY, KEY_RESERVED, 1));
    }
    void catalog() {
        QTemporaryDir temporary;
        Packs packs(temporary.path());
        QCOMPARE(packs.list().size(), 10);
        QCOMPARE(packs.path("../escape"), QString());
        QCOMPARE(packs.path("not-in-catalog"), QString());
        for (const auto &id : {"eg-crystal-purple", "eg-oreo", "cherrymx-blue-abs",
                               "cherrymx-black-abs", "cherrymx-black-pbt", "cherrymx-blue-pbt",
                               "cherrymx-brown-abs", "cherrymx-brown-pbt", "cherrymx-red-abs",
                               "topre-purple-hybrid-pbt"}) {
            QFile file(packs.path(id));
            QVERIFY(file.open(QIODevice::ReadOnly));
            QCOMPARE(file.read(4), QByteArray("RIFF"));
            file.seek(0);
            QVERIFY(!Mixer::decode(file.readAll()).isEmpty());
        }
        QVERIFY(!packs.install("../../escape").isEmpty());
        QVERIFY(!packs.busy());
    }
    void keySegmentsAndFallback() {
        Mixer mixer;
        const QJsonObject mapping = QJsonDocument::fromJson(
            R"({"30":[0,2],"57":[2,1],"28":[3,2]})").object();
        QVERIFY(mixer.reset({1000, 2000, 3000, -4000, -5000}, mapping));
        qint16 output[4]{};
        QVERIFY(mixer.play(KEY_A));
        mixer.render(output, 4);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(1000));
        QCOMPARE(qFromLittleEndian(output[1]), qint16(2000));
        QCOMPARE(output[2], qint16(0));
        QVERIFY(mixer.play(KEY_SPACE));
        mixer.render(output, 4);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(3000));
        QCOMPARE(output[1], qint16(0));
        QVERIFY(mixer.play(KEY_ENTER));
        QVERIFY(mixer.play(KEY_A));
        mixer.render(output, 4);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(-3000));
        QCOMPARE(qFromLittleEndian(output[1]), qint16(-3000));
        QCOMPARE(output[2], qint16(0));
        QVERIFY(mixer.play(999));
        mixer.render(output, 4);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(1000));
    }
    void releaseTransitions() {
        std::bitset<256> held;
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_A, 0, held), -1);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_A, 1, held), 1);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_A, 1, held), -1);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_A, 2, held), -1);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_A, 0, held), 0);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_A, 0, held), -1);
        QCOMPARE(Keyboard::transition(EV_KEY, BTN_LEFT, 1, held), -1);
        QCOMPARE(Keyboard::transition(EV_SYN, KEY_A, 1, held), -1);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_RESERVED, 1, held), -1);
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_SPACE, 1, held), 1);
        held.reset();
        QCOMPARE(Keyboard::transition(EV_KEY, KEY_SPACE, 0, held), -1);
    }
    void releaseSegments() {
        Mixer mixer;
        QVERIFY(mixer.reset({100, 200, -300, -400},
            QJsonDocument::fromJson(R"({"30":[0,2,2,2]})").object()));
        qint16 output[3]{};
        QVERIFY(mixer.play(KEY_A));
        mixer.render(output, 3);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(100));
        QVERIFY(mixer.play(KEY_A, true));
        mixer.render(output, 3);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(-300));
        QCOMPARE(qFromLittleEndian(output[1]), qint16(-400));
        QCOMPARE(output[2], qint16(0));
        QVERIFY(mixer.play(255, true));
        mixer.render(output, 3);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(-300));
        QVERIFY(mixer.play(KEY_A));
        QVERIFY(mixer.play(KEY_A, true));
        mixer.render(output, 3);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(-200));
        QVERIFY(mixer.reset({100, 200}, QJsonDocument::fromJson(R"({"30":[0,2]})").object()));
        QVERIFY(!mixer.play(KEY_A, true));
        QVERIFY(mixer.play(KEY_A));
    }
    void rejectsInvalidSegments() {
        for (const auto &json : {R"({"30":[-1,1]})", R"({"30":[0,0]})",
                                R"({"30":[4,2]})", R"({"256":[0,1]})",
                                R"({"x":[0,1]})", R"({"30":[0,0.5]})",
                                R"({"30":[0,1,2]})", R"({"30":[0,999999999999]})",
                                R"({"30":[0,1,-1,1]})", R"({"30":[0,1,3,2]})",
                                R"({"30":[0,1,1,0]})"}) {
            Mixer mixer;
            QVERIFY2(!mixer.reset({1, 2, 3, 4}, QJsonDocument::fromJson(json).object()), json);
            QVERIFY(!mixer.play());
        }
        Mixer mixer;
        QVERIFY(!mixer.reset(QVector<qint16>(96000)));
    }
    void physicalCodeTable() {
        const auto codes = Keymap::codes();
        QCOMPARE(codes["KeyA"].toInt(), int(KEY_A));
        QCOMPARE(codes["Space"].toInt(), int(KEY_SPACE));
        QCOMPARE(codes["Escape"].toInt(), int(KEY_ESC));
        QCOMPARE(codes["NumpadEnter"].toInt(), int(KEY_KPENTER));
    }
    void importedPackDiscovery() {
        QTemporaryDir temporary;
        const auto id = QString("custom-") + QString(24, 'a');
        const auto folder = temporary.filePath(id);
        QVERIFY(QDir().mkpath(folder));
        QFile source(":/sounds/eg-oreo.wav");
        QVERIFY(source.open(QIODevice::ReadOnly));
        QFile wav(folder + "/sound.wav");
        QVERIFY(wav.open(QIODevice::WriteOnly));
        QCOMPARE(wav.write(source.readAll()), source.size());
        wav.close();
        QFile keys(folder + "/keys.json");
        QVERIFY(keys.open(QIODevice::WriteOnly));
        keys.write(R"({"30":[0,2],"31":[2,2]})");
        keys.close();
        QFile metadata(folder + "/pack.json");
        QVERIFY(metadata.open(QIODevice::WriteOnly));
        metadata.write(R"({"id":"custom-aaaaaaaaaaaaaaaaaaaaaaaa","name":"  Imported <b>pack</b>  "})");
        metadata.close();

        Packs packs(temporary.path());
        QCOMPARE(packs.path(id), folder + "/sound.wav");
        QVERIFY(packs.perKey(id));
        QVERIFY(packs.imported(id));
        QCOMPARE(packs.mapping(id)["30"].toArray().size(), 2);
        QVERIFY(!packs.hasReleases(id));
        bool found = false;
        for (const auto &row : packs.list()) {
            const auto object = row.toObject();
            if (object["id"].toString() != id) continue;
            found = true;
            QVERIFY(object["installed"].toBool());
            QVERIFY(object["imported"].toBool());
            QCOMPARE(object["name"].toString(), QString("Imported <b>pack</b>"));
        }
        QVERIFY(found);
        // A custom directory missing its metadata is not selectable.
        QVERIFY(QDir().mkpath(temporary.filePath("custom-bbbbbbbbbbbbbbbbbbbbbbbb")));
        Packs incomplete(temporary.path());
        QVERIFY(incomplete.path("custom-bbbbbbbbbbbbbbbbbbbbbbbb").isEmpty());
    }
    void identicalImportDoesNotSignalInstallation() {
        if (QStandardPaths::findExecutable("python3").isEmpty()
            || QStandardPaths::findExecutable("ffmpeg").isEmpty())
            QSKIP("Python 3 and ffmpeg are required for local import");
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());
        const auto source = temporary.filePath("source");
        QVERIFY(QDir().mkpath(source));
        QVERIFY(QFile::copy(":/sounds/eg-oreo.wav", source + "/sound.wav"));
        QFile config(source + "/config.json");
        QVERIFY(config.open(QIODevice::WriteOnly));
        const QByteArray data = R"({"name":"Reimport","audio_file":"sound.wav",
            "definitions":{"KeyA":{"timing":[[0,10]]}}})";
        QCOMPARE(config.write(data), data.size());
        config.close();
        Packs packs(temporary.filePath("sounds"));
        QSignalSpy installed(&packs, &Packs::installed);
        QVERIFY(packs.importLocal(source).isEmpty());
        QVERIFY(!packs.importLocal(source).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!packs.busy(), 10000);
        QVERIFY2(packs.error().isEmpty(), qPrintable(packs.error()));
        QCOMPARE(installed.count(), 1);
        const auto id = installed.first().first().toString();
        QVERIFY(packs.imported(id));
        QVERIFY(packs.importLocal(source).isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!packs.busy(), 10000);
        QVERIFY2(packs.error().isEmpty(), qPrintable(packs.error()));
        QCOMPARE(installed.count(), 1);
        QVERIFY(packs.imported(id));
    }
    void physicalKeyMapping() {
        const auto keys = Keymap::fromMechvibes(R"({"definitions":{
            "KeyA":{"timing":[[1,3],[3,5]]},
            "KeyS":{"timing":[[4,6]]},
            "Space":{"timing":[[6,8]]},
            "Enter":{"timing":[[8,10]]},
            "ShiftRight":{"timing":[[10,12]]},
            "NumpadEnter":{"timing":[[12,14]]},
            "F11":{"timing":[[14,16]]}
        }})");
        QCOMPARE(keys[QString::number(KEY_A)].toArray()[0].toInt(), 48);
        QCOMPARE(keys[QString::number(KEY_A)].toArray()[1].toInt(), 96);
        QCOMPARE(keys[QString::number(KEY_A)].toArray()[2].toInt(), 144);
        QCOMPARE(keys[QString::number(KEY_A)].toArray()[3].toInt(), 96);
        QCOMPARE(keys[QString::number(KEY_S)].toArray()[0].toInt(), 192);
        QVERIFY(keys.contains(QString::number(KEY_SPACE)));
        QVERIFY(keys.contains(QString::number(KEY_ENTER)));
        QVERIFY(keys.contains(QString::number(KEY_RIGHTSHIFT)));
        QVERIFY(keys.contains(QString::number(KEY_KPENTER)));
        QVERIFY(keys.contains(QString::number(KEY_F11)));
        for (const auto &bad : {"{}", R"({"definitions":{"Unknown":{"timing":[[0,1]]}}})",
                                R"({"definitions":{"KeyA":{"timing":[[-1,1]]}}})",
                                R"({"definitions":{"KeyA":{"timing":[[1,1]]}}})",
                                R"({"definitions":{"KeyA":{"timing":[[0,120001]]}}})",
                                R"({"definitions":{"KeyA":{"timing":[[0,1],[-1,2]]}}})"})
            QVERIFY(Keymap::fromMechvibes(bad).isEmpty());
    }
    void builtinKeysDiffer() {
        QTemporaryDir temporary;
        Packs packs(temporary.path());
        QList<QVector<qint16>> presses;
        for (const auto &value : packs.list()) {
            const auto pack = value.toObject();
            if (!pack["builtin"].toBool()) continue;
            QVERIFY(pack["installed"].toBool());
            const auto id = pack["id"].toString();
            QFile wav(packs.path(id));
            QVERIFY(wav.open(QIODevice::ReadOnly));
            Mixer mixer;
            QVERIFY(mixer.reset(Mixer::decode(wav.readAll()), packs.mapping(id)));
            QVector<qint16> a(48000), s(48000), space(48000);
            QVERIFY(mixer.play(KEY_A));
            mixer.render(a.data(), size_t(a.size()));
            QVERIFY(!presses.contains(a));
            presses.append(a);
            QVERIFY(mixer.play(KEY_S));
            mixer.render(s.data(), size_t(s.size()));
            QVERIFY(mixer.play(KEY_SPACE));
            mixer.render(space.data(), size_t(space.size()));
            QVERIFY(a != s);
            QVERIFY(a != space);
            QVector<qint16> release(48000);
            QVERIFY(mixer.play(KEY_A, true));
            mixer.render(release.data(), size_t(release.size()));
            QVERIFY(a != release);
            QVERIFY(packs.perKey(id));
            QVERIFY(packs.hasReleases(id));
        }
        QCOMPARE(presses.size(), 10);
    }
    void bundledPackSelectionPersists() {
        QTemporaryDir temporary;
        {
            Engine engine(temporary.path());
            for (const auto &value : engine.status()["packs"].toArray()) {
                const auto pack = value.toObject();
                if (!pack["builtin"].toBool()) continue;
                const auto id = pack["id"].toString();
                const auto result = engine.command({"select", id});
                QVERIFY(result["ok"].toBool());
                QCOMPARE(result["selected"].toString(), id);
                QVERIFY(!result["captureActive"].toBool());
            }
        }
        Engine restored(temporary.path());
        QCOMPARE(restored.status()["selected"].toString(), QString("topre-purple-hybrid-pbt"));
    }
    void bundledPackSupersedesLegacyWithoutDeletingIt() {
        QTemporaryDir temporary;
        const auto name = temporary.filePath("eg-oreo.wav");
        QFile legacy(name);
        QVERIFY(legacy.open(QIODevice::WriteOnly));
        legacy.write("legacy");
        legacy.close();
        Packs packs(temporary.path());
        QCOMPARE(packs.path("eg-oreo"), QString(":/sounds/eg-oreo.wav"));
        QVERIFY(packs.perKey("eg-oreo"));
        QVERIFY(packs.hasReleases("eg-oreo"));
        QVERIFY(packs.install("eg-oreo").isEmpty());
        QVERIFY(!packs.busy());
        QVERIFY(legacy.open(QIODevice::ReadOnly));
        QCOMPARE(legacy.readAll(), QByteArray("legacy"));
        for (const auto &row : packs.list()) {
            if (row.toObject()["id"] == "eg-oreo") {
                QVERIFY(row.toObject()["installed"].toBool());
                QVERIFY(row.toObject()["builtin"].toBool());
                QVERIFY(!row.toObject()["upgradeAvailable"].toBool());
            }
        }
    }
    void boundedMixer() {
        Mixer mixer;
        mixer.reset({10000, 10000});
        for (int i = 0; i < 8; ++i) QVERIFY(mixer.play());
        QVERIFY(!mixer.play());
        qint16 output[3]{};
        mixer.render(output, 3);
        QVERIFY(qFromLittleEndian(output[0]) > 28000);
        QVERIFY(qFromLittleEndian(output[0]) < 32767);
        QCOMPARE(output[0], output[1]);
        QCOMPARE(output[2], qint16(0));
        QVERIFY(mixer.play());
        mixer.render(output, 3);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(10000));
        QCOMPARE(output[2], qint16(0));
        mixer.reset({-20000});
        QVERIFY(mixer.play());
        QVERIFY(mixer.play());
        mixer.render(output, 1);
        QVERIFY(qFromLittleEndian(output[0]) < -28000);
        QVERIFY(qFromLittleEndian(output[0]) > -32768);
    }
    void amplifiesQuietPairs() {
        Mixer mixer;
        const auto mapping = QJsonDocument::fromJson(R"({"30":[0,2,2,2]})").object();
        QVERIFY(mixer.reset({1000, -2000, 500, -1000}, mapping));
        mixer.amplify();
        qint16 output[2]{};
        QVERIFY(mixer.play(KEY_A));
        mixer.render(output, 2);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(8000));
        QCOMPARE(qFromLittleEndian(output[1]), qint16(-16000));
        QVERIFY(mixer.play(KEY_A, true));
        mixer.render(output, 2);
        QCOMPARE(qFromLittleEndian(output[0]), qint16(4000));
        QCOMPARE(qFromLittleEndian(output[1]), qint16(-8000));
        QCOMPARE(mixer.keys[KEY_A].gain, mixer.releases[KEY_A].gain);
        mixer.volume = 0;
        QVERIFY(mixer.play(KEY_A));
        mixer.render(output, 2);
        QCOMPARE(output[0], qint16(0));
        QCOMPARE(output[1], qint16(0));
    }
    void amplificationTargetAndSilence() {
        Mixer mixer;
        QVERIFY(mixer.reset({5000}));
        mixer.amplify();
        QVERIFY(mixer.play());
        qint16 output{};
        mixer.render(&output, 1);
        QVERIFY(std::abs(int(qFromLittleEndian(output)) - 24576) <= 1);
        QVERIFY(mixer.reset({0}));
        mixer.amplify();
        QVERIFY(mixer.play());
        mixer.render(&output, 1);
        QCOMPARE(output, qint16(0));
        QCOMPARE(mixer.fallback.gain, 1.0f);
        QVERIFY(mixer.reset({32767}));
        mixer.amplify();
        QCOMPARE(mixer.fallback.gain, 1.0f);
        for (int i = 0; i < 8; ++i) QVERIFY(mixer.play());
        mixer.render(&output, 1);
        QVERIFY(qFromLittleEndian(output) > 28000);
        QVERIFY(qFromLittleEndian(output) < 32767);
    }
    void rejectsMalformedAudio() {
        QVERIFY(Mixer::decode({}).isEmpty());
        QVERIFY(Mixer::decode(QByteArray(200000, 'x')).isEmpty());
        QFile file(":/sounds/eg-oreo.wav");
        QVERIFY(file.open(QIODevice::ReadOnly));
        auto wav = file.readAll();
        QVERIFY(Mixer::decode(wav.left(43)).isEmpty());
        wav[22] = 2;
        QVERIFY(Mixer::decode(wav).isEmpty());
        wav[22] = 1;
        wav[40] = char(0xff);
        wav[41] = char(0xff);
        wav[42] = char(0xff);
        wav[43] = char(0x7f);
        QVERIFY(Mixer::decode(wav).isEmpty());
    }
    void mixerVolume() {
        Mixer mixer;
        qint16 output{};
        for (int percent : {0, 25, 50, 100}) {
            mixer.reset({10000});
            mixer.volume = percent;
            QVERIFY(mixer.play());
            mixer.render(&output, 1);
            QCOMPARE(qFromLittleEndian(output), qint16(10000 * percent / 100));
        }
        mixer.reset({-10000});
        mixer.volume = 50;
        QVERIFY(mixer.play());
        mixer.render(&output, 1);
        QCOMPARE(qFromLittleEndian(output), qint16(-5000));
    }
    void volumePersistsAndValidates() {
        QTemporaryDir temporary;
        {
            Engine engine(temporary.path());
            QCOMPARE(engine.status()["volume"].toInt(), 100);
            QVERIFY(engine.command({"volume", "42"})["ok"].toBool());
            for (const auto &invalid : {"-1", "101", "0.5", "NaN", "", "9999999999999999"}) {
                QVERIFY(!engine.command({"volume", invalid})["ok"].toBool());
                QCOMPARE(engine.status()["volume"].toInt(), 42);
            }
            QVERIFY(engine.command({"volume", "0"})["ok"].toBool());
            QCOMPARE(engine.status()["volume"].toInt(), 0);
        }
        Engine restored(temporary.path());
        QCOMPARE(restored.status()["volume"].toInt(), 0);
        QVERIFY(!restored.status()["enabled"].toBool());
    }
    void invalidSavedVolume() {
        for (const auto &json : {"{\"volume\":-1}", "{\"volume\":101}",
                                "{\"volume\":\"50\"}", "{\"volume\":0.5}", "{}"}) {
            QTemporaryDir temporary;
            QFile file(temporary.filePath("state.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(json);
            file.close();
            Engine engine(temporary.path());
            QCOMPARE(engine.status()["volume"].toInt(), 100);
        }
    }
    void initiallyDisabled() {
        QTemporaryDir temporary;
        Engine engine(temporary.path());
        const auto state = engine.status();
        QVERIFY(state["ok"].toBool());
        QVERIFY(!state["enabled"].toBool());
        QVERIFY(!state["ready"].toBool());
        QCOMPARE(state["keyboards"].toInt(), 0);
        QCOMPARE(state["selected"].toString(), QString("eg-oreo"));
    }
    void selectionPersists() {
        QTemporaryDir temporary;
        {
            Engine engine(temporary.path());
            QVERIFY(engine.command({"select", "cherrymx-blue-abs"})["ok"].toBool());
            QVERIFY(!engine.command({"select", "../escape"})["ok"].toBool());
            QCOMPARE(engine.status()["selected"].toString(), QString("cherrymx-blue-abs"));
            QVERIFY(engine.command({"off"})["ok"].toBool());
        }
        Engine restored(temporary.path());
        QCOMPARE(restored.status()["selected"].toString(), QString("cherrymx-blue-abs"));
        QVERIFY(!restored.status()["enabled"].toBool());
        QVERIFY(!restored.command({"toggle", "extra"})["ok"].toBool());
    }
    void invalidSavedState() {
        QTemporaryDir temporary;
        QFile file(temporary.filePath("state.json"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"selected\":\"../../escape\",\"enabled\":false}");
        file.close();
        Engine engine(temporary.path());
        QCOMPARE(engine.status()["selected"].toString(), QString("eg-oreo"));
        QVERIFY(!engine.status()["enabled"].toBool());
    }
    void retiredSynthSelectionFallsBack() {
        for (const auto &id : {"soft", "click", "thock", "pop", "clack", "tap",
                               "snap", "marble", "bamboo", "typewriter"}) {
            QTemporaryDir temporary;
            QFile file(temporary.filePath("state.json"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QJsonDocument(QJsonObject{{"selected", id}, {"enabled", false},
                                                {"volume", 37}}).toJson());
            file.close();
            Engine engine(temporary.path());
            const auto state = engine.status();
            QVERIFY(state["ok"].toBool());
            QCOMPARE(state["selected"].toString(), QString("eg-oreo"));
            QCOMPARE(state["volume"].toInt(), 37);
            QVERIFY(!state["enabled"].toBool());
        }
    }
    void saveFailureVisible() {
        QTemporaryDir temporary;
        QFile file(temporary.filePath("not-a-directory"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        Engine engine(file.fileName());
        auto state = engine.command({"select", "cherrymx-blue-abs"});
        QVERIFY(!state["ok"].toBool());
        QVERIFY(!state["error"].toString().isEmpty());
        QVERIFY(!engine.command({"status"})["ok"].toBool());
    }
};

QTEST_GUILESS_MAIN(OmonkeyTests)
#include "tests.moc"
