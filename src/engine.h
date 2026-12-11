#pragma once

#include "keyboard.h"
#include "packs.h"
#include "audio.h"
#include "sessionlock.h"
#include <QJsonObject>
#include <QTimer>

class Engine final : public QObject {
    Q_OBJECT
public:
    explicit Engine(QString directory, QObject *parent = nullptr, SessionLock *monitor = nullptr);
    QJsonObject command(const QStringList &args);
    QJsonObject status() const;
private:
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
    bool releaseEnabled = true;
    int volume = 100;
    Keyboard keyboard;
    Packs packs;
    Audio audio;
    Audio previewAudio;
    QTimer previewTimeout;
    QTimer connectionTimeout;
    SessionLock *session;
};
