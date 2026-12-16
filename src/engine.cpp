#include "engine.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>

Engine::Engine(QString directory, QObject *parent, SessionLock *monitor,
               std::unique_ptr<Audio> playback)
    : QObject(parent), directory(std::move(directory)),
      keyboard(this), packs(this->directory + "/sounds", this),
      audio(playback ? std::move(playback) : std::make_unique<Audio>()),
      session(monitor ? monitor : new SessionLock(this)) {
    QFile file(this->directory + "/state.json");
    bool restoreEnabled = false;
    if (file.open(QIODevice::ReadOnly) && file.size() < 4096) {
        const auto state = QJsonDocument::fromJson(file.readAll()).object();
        if (!packs.path(state["selected"].toString()).isEmpty())
            selected = state["selected"].toString();
        restoreEnabled = state["enabled"].toBool();
        releaseEnabled = state["releaseEnabled"].toBool(true);
        const int savedVolume = state["volume"].toInt(100);
        if (savedVolume >= 0 && savedVolume <= 100) volume = savedVolume;
        const auto savedKeyboard = state.contains("keyboard") ? state["keyboard"].toString() : QString("all");
        // Invalid saved filters fail closed instead of expanding capture to all devices.
        keyboard.select(Keyboard::validSelection(savedKeyboard) ? savedKeyboard
            : "by-id/unavailable-event-kbd");
        for (const auto &value : state["favorites"].toArray()) {
            const auto id = value.toString();
            if (favorites.size() < 32 && !favorites.contains(id) && !packs.path(id).isEmpty())
                favorites.append(id);
        }
    }
    audio->setVolume(volume);
    previewAudio.setVolume(volume);
    connect(&keyboard, &Keyboard::pressed, this, [this](unsigned key) {
        if (active && canCapture()) audio->play(key);
    });
    connect(&keyboard, &Keyboard::released, this, [this](unsigned key) {
        if (active && releaseEnabled && canCapture()) audio->play(key, true);
    });
    connect(session, &SessionLock::changed, this, &Engine::updateActivity);
    // Pulse callbacks run on its mainloop thread. A queued notification is only
    // a wakeup: inspect the current stream, never act on a past stream's state.
    connect(audio.get(), &Audio::healthChanged, this, [this] {
        if (canCapture() && audio->active()) updateActivity();
    }, Qt::QueuedConnection);
    retry.setSingleShot(true);
    connect(&retry, &QTimer::timeout, this, [this] {
        if (canCapture()) updateActivity();
    });
    connect(&packs, &Packs::installed, this, [this](const QString &id) {
        if (id == selected && (active || audio->active())) {
            if (!loadSound()) { setEnabled(false); save(); }
        }
    });
    previewTimeout.setSingleShot(true);
    connect(&previewTimeout, &QTimer::timeout, this, [this] {
        previewAudio.stop();
    });
    connectionTimeout.setSingleShot(true);
    connect(&connectionTimeout, &QTimer::timeout, this, [this] {
        if (canCapture() && audio->active() && !audio->ready())
            retryOutput(audio->outputFailed() ? audio->error() : "Audio connection timed out. Check PipeWire and try again.");
    });
    if (restoreEnabled) setEnabled(true);
}

bool Engine::canCapture() const {
    return enabled && session->state() == SessionLock::Unlocked;
}

void Engine::updateActivity() {
    if (!syncActivity()) { setEnabled(false); save(); }
}

void Engine::retryOutput(const QString &error) {
    recoveryError = error;
    active = false;
    keyboard.stop();
    connectionTimeout.stop();
    audio->stop();
    if (canCapture()) {
        retry.start(retryDelay);
        retryDelay = std::min(retryDelay * 2, 8000);
    }
}

bool Engine::loadSound() {
    // A pack reload suspends capture, not an established hotplug subscription.
    if (active && keyboard.selection() == "all") resumeAllWatcher = true;
    active = false;
    keyboard.stop();
    if (!audio->start(packs.path(selected), packs.mapping(selected))) {
        if (audio->outputFailed()) {
            retryOutput(audio->error());
            return true;
        }
        lastError = audio->error();
        audio->stop();
        return false;
    }
    connectionTimeout.start(3000);
    return true;
}

bool Engine::setEnabled(bool value) {
    enabled = value;
    if (!enabled) resumeAllWatcher = false;
    if (!syncActivity()) { enabled = false; return false; }
    // A connecting stream cannot capture yet, but "on" must report input errors now.
    if (canCapture() && !active && !resumeAllWatcher && audio->active() && !keyboard.checkReadable()) {
        lastError = keyboard.error();
        setEnabled(false);
        return false;
    }
    return true;
}

bool Engine::syncActivity() {
    if (!canCapture()) {
        retry.stop();
        retryDelay = InitialRetryDelay;
        recoveryError.clear();
        active = false;
        keyboard.stop();
        connectionTimeout.stop();
        previewTimeout.stop();
        audio->stop();
        previewAudio.stop();
        return true;
    }
    if (retry.isActive()) return true;
    if (!audio->active()) return loadSound();
    if (audio->outputFailed()) {
        retryOutput(audio->error());
        return true;
    }
    if (!audio->ready() || active) return true;
    connectionTimeout.stop();
    recoveryError.clear();
    retryDelay = InitialRetryDelay;
    if (!keyboard.start(resumeAllWatcher)) {
        lastError = keyboard.error();
        audio->stop();
        return false;
    }
    resumeAllWatcher = false;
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
                                               {"volume", volume}, {"keyboard", keyboard.selection()},
                                               {"favorites", QJsonArray::fromStringList(favorites)},
                                               {"releaseEnabled", releaseEnabled}})
                          .toJson(QJsonDocument::Compact);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        lastError = "Cannot save Omonkey settings. Check disk space and permissions.";
        return false;
    }
    return true;
}

QJsonObject Engine::status() const {
    QString error = lastError.isEmpty() ? packs.error() : lastError;
    if (lastError.isEmpty() && !recoveryError.isEmpty()) error = recoveryError;
    if (!audio->error().isEmpty()) error = audio->error();
    if (!previewAudio.error().isEmpty()) error = previewAudio.error();
    if (active && keyboard.count() == 0) error = keyboard.error();
    if (enabled && session->state() == SessionLock::Unknown && error.isEmpty())
        error = "Keyboard sounds paused: waiting for compositor lock state.";
    return {{"ok", error.isEmpty()}, {"enabled", enabled}, {"ready", audio->ready()},
            {"selected", selected}, {"volume", volume}, {"favorites", QJsonArray::fromStringList(favorites)},
            {"perKey", packs.perKey(selected)},
            {"releaseSounds", packs.hasReleases(selected)},
            {"releaseEnabled", releaseEnabled},
            {"paused", enabled && session->state() != SessionLock::Unlocked},
            {"pauseReason", session->state() == SessionLock::Unlocked ? ""
                : session->state() == SessionLock::Locked ? "locked" : "session-unavailable"},
            {"captureActive", active && keyboard.count() > 0},
            {"keyboardSelection", keyboard.selection()}, {"keyboardDevices", Keyboard::available()},
            {"previewActive", previewAudio.active()},
            {"previewReady", previewAudio.ready()},
            {"keyboards", keyboard.count()}, {"busy", packs.busy()},
            {"downloading", packs.isDownloading()}, {"importing", packs.isImporting()},
            {"error", error}, {"packs", packs.list()}};
}

QJsonObject Engine::command(const QStringList &args) {
    const QString action = args.value(0);
    if (action == "status" && args.size() == 1) return status();
    if ((action == "import" && (args.size() == 1 || args.size() == 2))
        || (action == "import-status" && args.size() == 2)) {
        QString id = args.value(1);
        QString error;
        if (action == "import") {
            lastError = packs.importLocal(args.value(1));
            error = lastError;
            id = error.isEmpty() ? packs.importId() : QString();
        }
        if (error.isEmpty()) error = packs.importError(id);
        auto result = status();
        result["importId"] = id;
        result["importing"] = packs.isImporting() && id == packs.importId();
        result["ok"] = error.isEmpty();
        result["error"] = error;
        return result;
    }
    lastError.clear();
    if ((action == "on" || action == "off" || action == "toggle") && args.size() == 1) {
        if (setEnabled(action == "on" || (action == "toggle" && !enabled))) save();
    } else if (action == "select" && args.size() == 2) {
        if (packs.path(args[1]).isEmpty()) lastError = "Sound is not installed.";
        else {
            selected = args[1];
            if (active || audio->active()) {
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
            audio->setVolume(volume);
            previewAudio.setVolume(volume);
            save();
        }
    } else if (action == "download" && args.size() == 2) {
        lastError = packs.install(args[1]);
    } else if (action == "release-sounds" && args.size() == 2) {
        if (args[1] != "on" && args[1] != "off")
            lastError = "Release sounds must be on or off.";
        else {
            const bool previous = releaseEnabled;
            releaseEnabled = args[1] == "on";
            if (!save()) releaseEnabled = previous;
        }
    } else if (action == "rename" && args.size() == 3) {
        lastError = packs.rename(args[1], args[2]);
    } else if (action == "favorite" && args.size() == 3) {
        if (packs.path(args[1]).isEmpty()) lastError = "Sound is not installed.";
        else if (args[2] != "on" && args[2] != "off") lastError = "Favorite must be on or off.";
        else if (args[2] == "on" && !favorites.contains(args[1]) && favorites.size() >= 32)
            lastError = "At most 32 favorite sounds can be saved.";
        else {
            const auto previous = favorites;
            if (args[2] == "off") favorites.removeAll(args[1]);
            else if (!favorites.contains(args[1])) favorites.append(args[1]);
            if (!save()) favorites = previous;
        }
    } else if (action == "keyboard" && args.size() == 2) {
        if (!Keyboard::validSelection(args[1])) lastError = "Invalid keyboard ID. Use an ID from status or all.";
        else {
            resumeAllWatcher = false;
            keyboard.select(args[1]);
            active = false;
            if (!syncActivity()) enabled = false;
            save();
        }
    } else if (action == "remove" && args.size() == 2) {
        if (args[1] == selected) lastError = "Select another sound before removing this pack.";
        else {
            lastError = packs.remove(args[1]);
            if (lastError.isEmpty() && favorites.removeAll(args[1])) save();
        }
    } else if (action == "preview" && (args.size() == 1 || args.size() == 2)) {
        if (session->state() != SessionLock::Unlocked) {
            auto result = status();
            result["ok"] = false;
            result["error"] = "Preview is unavailable while the screen is locked or lock state is unknown.";
            return result;
        }
        const auto id = args.size() == 2 ? args[1] : selected;
        if (packs.path(id).isEmpty()) lastError = "Sound is not installed.";
        else if (!previewAudio.start(packs.path(id), packs.mapping(id))) {
            lastError = previewAudio.error();
            previewAudio.stop();
        } else {
            previewAudio.play(30, false, true);
            previewTimeout.start(2000);
        }
    } else lastError = "Unknown command or invalid arguments.";
    return status();
}
