#pragma once

#include "keyboard.h"
#include "packs.h"
#include "audio.h"
#include "sessionlock.h"
#include <QJsonObject>
#include <QTimer>
#include <memory>

class Engine final : public QObject {
    Q_OBJECT
public:
    explicit Engine(QString directory, QObject *parent = nullptr, SessionLock *monitor = nullptr,
                    std::unique_ptr<Audio> playback = {});
    QJsonObject command(const QStringList &args);
    QJsonObject status() const;
private:
    bool canCapture() const;
    void updateActivity();
    void retryOutput(const QString &error);
    bool loadSound();
    bool setEnabled(bool value);
    bool syncActivity();
    bool save();
    QString directory;
    QString selected = "eg-oreo";
    QStringList favorites;
    QString lastError;
    bool enabled = false;
    bool active = false;
    bool resumeAllWatcher = false;
    bool releaseEnabled = true;
    int volume = 100;
    Keyboard keyboard;
    Packs packs;
    std::unique_ptr<Audio> audio;
    Audio previewAudio;
    QTimer previewTimeout;
    QTimer connectionTimeout;
    QTimer retry;
    static constexpr int InitialRetryDelay = 250;
    int retryDelay = InitialRetryDelay;
    QString recoveryError;
    SessionLock *session;
};
