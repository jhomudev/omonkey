#pragma once

#include "portal.h"
#include <QObject>
#include <QCache>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTemporaryDir>
#include <memory>
#include <functional>

class Packs final : public QObject {
    Q_OBJECT
public:
    explicit Packs(QString directory, QObject *parent = nullptr);
    QJsonArray list() const;
    QString path(const QString &id) const;
    QJsonObject mapping(const QString &id) const;
    bool perKey(const QString &id) const;
    bool hasReleases(const QString &id) const;
    bool imported(const QString &id) const;
    QString importLocal(const QString &source = {});
    QString importId() const { return currentImport; }
    QString importError(const QString &id) const;
    QString install(const QString &id);
    QString rename(const QString &id, const QString &name);
    QString remove(const QString &id);
    bool busy() const { return downloading || importing; }
    bool isDownloading() const { return downloading; }
    bool isImporting() const { return importing; }
    QString error() const { return lastError; }
    static bool validId(const QString &id);
signals:
    void changed();
    void installed(const QString &id);
private:
    QString directory;
    bool downloading = false;
    bool importing = false;
    QString lastError;
    QString currentImport;
    QCache<QString, QString> completedImports{32};
    QNetworkAccessManager network;
    QJsonArray catalog;
    QJsonObject names;
    Portal chooser;
    std::unique_ptr<QTemporaryDir> temporary;
    void finish(const QString &error = {});
    void beginImport(const QString &source);
    QString importedName(const QString &id) const;
    void fetch(const QUrl &url, const QByteArray &hash, qint64 limit,
               std::function<void(QByteArray)> done);
    void convert(const QByteArray &audio, const QJsonObject &mapping, const QJsonObject &entry);
};
