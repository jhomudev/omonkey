#include "engine.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

Engine::Engine(QString directory, QObject *parent, SessionLock *monitor)
    : QObject(parent), directory(std::move(directory)),
      keyboard(this), packs(this->directory + "/sounds", this),
      session(monitor ? monitor : new SessionLock(this)) {
    QFile file(this->directory + "/state.json");
    bool restoreEnabled = false;
    if (file.open(QIODevice::ReadOnly) && file.size() < 4096) {
        const auto state = QJsonDocument::fromJson(file.readAll()).object();
        if (!packs.path(state["selected"].toString()).isEmpty())
            selected = state["selected"].toString();
        restoreEnabled = state["enabled"].toBool();
        const int savedVolume = state["volume"].toInt(100);
        if (savedVolume >= 0 && savedVolume <= 100) volume = savedVolume;
    }
    audio.setVolume(volume);
    connect(&keyboard, &Keyboard::pressed, this, [this](unsigned key) {
        if (active && session->state() == SessionLock::Unlocked) audio.play(key);
    });
    connect(&keyboard, &Keyboard::released, this, [this](unsigned key) {
        if (active && session->state() == SessionLock::Unlocked) audio.play(key, true);
    });
    connect(session, &SessionLock::changed, this, [this] {
        if (!syncActivity()) { enabled = false; save(); }
    });
    connect(&packs, &Packs::installed, this, [this](const QString &id) {
        if (id == selected && (active || audio.active())) {
            if (!loadSound()) { setEnabled(false); save(); }
        }
    });
    previewTimeout.setSingleShot(true);
    connect(&previewTimeout, &QTimer::timeout, this, [this] {
        if (!active) audio.stop();
    });
    connectionTimeout.setSingleShot(true);
    connect(&connectionTimeout, &QTimer::timeout, this, [this] {
        if (!audio.ready() && active) {
            lastError = audio.error().isEmpty() ? "Audio connection timed out. Check PipeWire and try again."
                                                : audio.error();
            setEnabled(false);
            save();
        }
    });
    if (restoreEnabled) setEnabled(true);
}

bool Engine::loadSound() {
    if (!audio.start(packs.path(selected), packs.mapping(selected))) {
        lastError = audio.error();
        audio.stop();
        return false;
    }
    connectionTimeout.start(3000);
    return true;
}

bool Engine::setEnabled(bool value) {
    enabled = value;
    if (!syncActivity()) { enabled = false; return false; }
    return true;
}

bool Engine::syncActivity() {
    if (!enabled || session->state() != SessionLock::Unlocked) {
        active = false;
        keyboard.stop();
        connectionTimeout.stop();
        previewTimeout.stop();
        audio.stop();
        return true;
    }
    if (active) return true;
    if (!loadSound()) return false;
    if (!keyboard.start()) {
        lastError = keyboard.error();
        audio.stop();
        return false;
    }
    active = true;
    return true;
}

bool Engine::save() {
    if (!QDir().mkpath(directory)) {
        lastError = "Cannot create Omonkey settings directory.";
        return false;
    }
    QSaveFile file(directory + "/state.json");
    const auto data = QJsonDocument(QJsonObject{{"selected", selected}, {"enabled", enabled},
                                               {"volume", volume}})
                          .toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        lastError = "Cannot save Omonkey settings. Check disk space and permissions.";
        return false;
    }
    return true;
}

QJsonObject Engine::status() const {
    QString error = lastError.isEmpty() ? packs.error() : lastError;
    if (!audio.error().isEmpty()) error = audio.error();
    if (active && keyboard.count() == 0) error = keyboard.error();
    if (enabled && session->state() == SessionLock::Unknown && error.isEmpty())
        error = "Keyboard sounds paused: waiting for compositor lock state.";
    return {{"ok", error.isEmpty()}, {"enabled", enabled}, {"ready", audio.ready()},
            {"selected", selected}, {"volume", volume}, {"perKey", packs.perKey(selected)},
            {"releaseSounds", packs.hasReleases(selected)},
            {"paused", enabled && session->state() != SessionLock::Unlocked},
            {"pauseReason", session->state() == SessionLock::Unlocked ? ""
                : session->state() == SessionLock::Locked ? "locked" : "session-unavailable"},
            {"captureActive", active},
            {"keyboards", keyboard.count()}, {"busy", packs.busy()},
            {"downloading", packs.isDownloading()}, {"importing", packs.isImporting()},
            {"error", error}, {"packs", packs.list()}};
}

QJsonObject Engine::command(const QStringList &args) {
    const QString action = args.value(0);
    if (action == "status" && args.size() == 1) return status();
    lastError.clear();
    if ((action == "on" || action == "off" || action == "toggle") && args.size() == 1) {
        if (setEnabled(action == "on" || (action == "toggle" && !enabled))) save();
    } else if (action == "select" && args.size() == 2) {
        if (packs.path(args[1]).isEmpty()) lastError = "Sound is not installed.";
        else {
            selected = args[1];
            if (active || audio.active()) {
                if (!loadSound()) setEnabled(false);
            }
            save();
        }
    } else if (action == "volume" && args.size() == 2) {
        bool valid = false;
        const int percent = args[1].toInt(&valid);
        if (!valid || percent < 0 || percent > 100)
            lastError = "Volume must be an integer between 0 and 100.";
        else {
            volume = percent;
            audio.setVolume(volume);
            save();
        }
    } else if (action == "download" && args.size() == 2) {
        lastError = packs.install(args[1]);
    } else if (action == "import" && (args.size() == 1 || args.size() == 2)) {
        lastError = packs.importLocal(args.size() == 2 ? args[1] : QString());
    } else if (action == "preview" && args.size() == 1) {
        if (session->state() != SessionLock::Unlocked) {
            auto result = status();
            result["ok"] = false;
            result["error"] = "Preview is unavailable while the screen is locked or lock state is unknown.";
            return result;
        } else if (audio.active() || loadSound()) {
            audio.play(30, false, true);
            previewTimeout.start(2000);
        }
    } else lastError = "Unknown command or invalid arguments.";
    return status();
}
