#pragma once

#include <QDBusContext>
#include <QObject>
#include <QVariantMap>

class QDBusPendingCallWatcher;
class QDBusServiceWatcher;

// Minimal org.freedesktop.portal.FileChooser client. The chooser is only
// opened on an explicit import request, never during keyboard capture.
class Portal final : public QObject, protected QDBusContext {
    Q_OBJECT
public:
    explicit Portal(QObject *parent = nullptr);
    ~Portal() override;
    void openFile(const QString &title);
signals:
    void selected(const QString &path);
    void cancelled();
    void failed(const QString &error);
private slots:
    void handleResponse(uint response, const QVariantMap &results);
private:
    void request(const QString &method, const QString &title, QVariantMap options);
    bool listen(const QString &path);
    void clear();
    QString pendingPath;
    QDBusPendingCallWatcher *pending = nullptr;
    QDBusServiceWatcher *ownerWatch = nullptr;
    int generation = 0;
    bool active = false;
};
