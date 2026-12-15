#include "packs.h"
#include "audio.h"
#include "keymap.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>

static constexpr qint64 MaxDownload = 4 * 1024 * 1024;
static constexpr int MaxImportPath = 2048;

Packs::Packs(QString directory, QObject *parent)
    : QObject(parent), directory(std::move(directory)) {
    QFile file(":/catalog.json");
    if (file.open(QIODevice::ReadOnly))
        catalog = QJsonDocument::fromJson(file.readAll()).array();
    QFile labels(this->directory + "/names.json");
    if (labels.open(QIODevice::ReadOnly) && labels.size() <= 65536)
        names = QJsonDocument::fromJson(labels.readAll()).object();
    connect(&chooser, &Portal::selected, this, [this](const QString &path) {
        if (importing) beginImport(path);
    });
    connect(&chooser, &Portal::cancelled, this, [this] {
        if (importing) finish();
    });
    connect(&chooser, &Portal::failed, this, [this](const QString &error) {
        if (importing) finish(error);
    });
}

bool Packs::validId(const QString &id) {
    static const QRegularExpression pattern("\\A[a-z][a-z0-9-]{0,63}\\z");
    return pattern.match(id).hasMatch();
}

QString Packs::path(const QString &id) const {
    if (!validId(id)) return {};
    if (QFile::exists(":/sounds/" + id + ".wav"))
        return ":/sounds/" + id + ".wav";
    if (imported(id)) return directory + "/" + id + "/sound.wav";
    for (const auto &value : catalog) {
        if (value.toObject()["id"].toString() == id) {
            if (perKey(id)) return directory + "/" + id + "/sound.wav";
            const auto name = directory + "/" + id + ".wav";
            return QFileInfo::exists(name) ? name : QString();
        }
    }
    return {};
}

bool Packs::perKey(const QString &id) const {
    if (!validId(id)) return false;
    if (QFile::exists(":/sounds/" + id + ".wav")) return true;
    if (imported(id)) return true;
    return QFileInfo::exists(directory + "/" + id + "/sound.wav")
        && QFileInfo::exists(directory + "/" + id + "/keys.json");
}

bool Packs::imported(const QString &id) const {
    if (!validId(id) || !id.startsWith("custom-")) return false;
    const auto base = directory + "/" + id + "/";
    return QFileInfo::exists(base + "sound.wav") && QFileInfo::exists(base + "keys.json")
        && QFileInfo::exists(base + "pack.json");
}

QString Packs::importedName(const QString &id) const {
    QFile file(directory + "/" + id + "/pack.json");
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4096) return {};
    const auto name = names.contains(id) ? names[id].toString()
        : QJsonDocument::fromJson(file.readAll()).object()["name"].toString();
    QString clean;
    for (const QChar c : name)
        if (c.category() != QChar::Other_Control) clean.append(c);
    clean = clean.trimmed();
    return clean.isEmpty() ? id : clean.left(80);
}

QJsonObject Packs::mapping(const QString &id) const {
    if (!perKey(id)) return {};
    const bool builtin = QFile::exists(":/sounds/" + id + ".wav");
    QFile file(builtin ? ":/sounds/" + id + ".json" : directory + "/" + id + "/keys.json");
    if (!file.open(QIODevice::ReadOnly) || file.size() > 65536) return {};
    const auto data = file.readAll();
    return builtin ? Keymap::fromMechvibes(data) : QJsonDocument::fromJson(data).object();
}

QJsonArray Packs::list() const {
    QJsonArray rows;
    for (const auto &value : catalog) {
        auto row = value.toObject();
        const auto id = row["id"].toString();
        row = {{"id", id}, {"name", row["name"]},
               {"installed", !path(id).isEmpty()},
               {"builtin", QFile::exists(":/sounds/" + id + ".wav")}, {"perKey", perKey(id)},
               {"releaseSounds", hasReleases(id)},
               {"upgradeAvailable", !path(id).isEmpty() && !hasReleases(id)}};
        rows.append(row);
    }
    const auto entries = QDir(directory).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto &entry : entries) {
        const auto id = entry.fileName();
        if (!imported(id)) continue;
        rows.append(QJsonObject{{"id", id}, {"name", importedName(id)},
                                {"installed", true}, {"builtin", false}, {"perKey", true},
                                {"releaseSounds", hasReleases(id)}, {"imported", true}});
    }
    return rows;
}

bool Packs::hasReleases(const QString &id) const {
    const auto keys = mapping(id);
    if (keys.isEmpty()) return false;
    for (auto it = keys.begin(); it != keys.end(); ++it)
        if (it.value().toArray().size() != 4) return false;
    return true;
}

QString Packs::rename(const QString &id, const QString &name) {
    if (busy()) return "Another sound operation is already in progress.";
    if (!imported(id)) return "Only installed imported packs can be renamed.";
    const auto clean = name.trimmed();
    if (clean.isEmpty() || clean.size() > 80)
        return "Pack names must contain 1 to 80 characters.";
    for (const auto c : clean)
        if (!c.isPrint()) return "Pack names cannot contain control characters.";
    auto updated = names;
    updated[id] = clean;
    const auto data = QJsonDocument(updated).toJson(QJsonDocument::Compact);
    if (data.size() > 65536) return "Too many saved pack names.";
    // Keep source metadata untouched so identical reimports still deduplicate.
    QSaveFile file(directory + "/names.json");
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit())
        return "Cannot save the pack name. Check disk space and permissions.";
    names = updated;
    lastError.clear();
    emit changed();
    return {};
}

QString Packs::remove(const QString &id) {
    if (busy()) return "Another sound operation is already in progress.";
    if (!imported(id)) return "Only installed imported packs can be removed.";
    const auto base = directory + "/" + id;
    if (QFileInfo(directory).isSymLink() || QFileInfo(base).isSymLink())
        return "Refusing to remove a linked sound directory.";
    const auto entries = QDir(base).entryInfoList(QDir::AllEntries | QDir::Hidden
                                                 | QDir::System | QDir::NoDotAndDotDot);
    const QStringList owned{"sound.wav", "keys.json", "pack.json"};
    for (const auto &entry : entries)
        if (!owned.contains(entry.fileName()) || !entry.isFile() || entry.isSymLink())
            return "The pack contains unexpected files or links. Move it out of the sounds directory manually.";
    if (!QDir(base).removeRecursively())
        return "Cannot completely remove the pack. Check filesystem permissions.";
    lastError.clear();
    emit changed();
    return {};
}

void Packs::finish(const QString &error) {
    if (importing) completedImports.insert(currentImport, new QString(error));
    lastError = error;
    downloading = false;
    importing = false;
    temporary.reset();
    emit changed();
}

QString Packs::install(const QString &id) {
    if (busy()) return "Another sound operation is already in progress.";
    QJsonObject entry;
    for (const auto &value : catalog)
        if (value.toObject()["id"].toString() == id) entry = value.toObject();
    if (entry.isEmpty()) return "Unknown downloadable sound.";
    if (hasReleases(id)) return {};
    if (!QDir().mkpath(directory))
        return "Cannot create sound download directory.";
    temporary = std::make_unique<QTemporaryDir>(directory + "/.download-XXXXXX");
    if (!temporary->isValid()) return "Cannot create sound download directory.";
    downloading = true;
    lastError.clear();
    const QString base = "https://raw.githubusercontent.com/hainguyents13/mechvibes/"
                         "5b5fb798101516efe60385bd2a2744616471eccf/soundpacks/keyboard/";
    const auto packUrl = base + id + "/";
    fetch(QUrl(packUrl + "config.json"), entry["configSha256"].toString().toLatin1(), 65536,
          [this, entry, packUrl](QByteArray config) {
        const auto keys = Keymap::fromMechvibes(config);
        if (keys.isEmpty()) { finish("Invalid Mechvibes key mapping."); return; }
        const auto id = entry["id"].toString();
        if (perKey(id)) {
            QFile wav(path(id));
            Mixer check;
            if (!wav.open(QIODevice::ReadOnly) || wav.size() > Mixer::MaxWavBytes
                || !check.reset(Mixer::decode(wav.readAll()), keys)) {
                finish("Existing audio does not match its updated key mapping."); return;
            }
            QSaveFile metadata(directory + "/" + id + "/keys.json");
            const auto data = QJsonDocument(keys).toJson(QJsonDocument::Compact);
            if (!metadata.open(QIODevice::WriteOnly) || metadata.write(data) != data.size()
                || !metadata.commit()) {
                finish("Cannot update key mapping."); return;
            }
            finish();
            emit installed(id);
            return;
        }
        fetch(QUrl(packUrl + entry["file"].toString()), entry["sha256"].toString().toLatin1(),
              MaxDownload, [this, entry, keys](QByteArray data) { convert(data, keys, entry); });
    });
    emit changed();
    return {};
}

QString Packs::importError(const QString &id) const {
    if (importing && id == currentImport) return {};
    if (const auto *error = completedImports.object(id)) return *error;
    return "Import result is no longer available.";
}

QString Packs::importLocal(const QString &source) {
    if (busy()) return "Another sound operation is already in progress.";
    lastError.clear();
    currentImport = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (source.isEmpty()) {
        importing = true;
        emit changed();
        chooser.openFile(tr("Import Mechvibes pack"));
        return {};
    }
    beginImport(source);
    return {};
}

void Packs::beginImport(const QString &source) {
    if (!importing) {
        importing = true;
        emit changed();
    }
    if (source.isEmpty() || source.size() > MaxImportPath) {
        finish("The import path is invalid or too long.");
        return;
    }
    const QFileInfo info(source);
    if (!info.exists()) {
        finish("The selected pack was not found.");
        return;
    }
    if (!QDir().mkpath(directory)) {
        finish("Cannot create the sounds directory.");
        return;
    }
    temporary = std::make_unique<QTemporaryDir>(directory + "/.import-XXXXXX");
    if (!temporary->isValid()) {
        finish("Cannot create an import staging folder.");
        return;
    }
    const auto output = temporary->filePath("out");
    if (!QDir().mkpath(output)) {
        finish("Cannot create an import staging folder.");
        return;
    }
    QFile resource(":/tools/import-pack.py");
    QFile script(temporary->filePath("import-pack.py"));
    if (!resource.open(QIODevice::ReadOnly) || !script.open(QIODevice::WriteOnly)
        || script.write(resource.readAll()) < 0 || !script.flush()) {
        finish("Cannot prepare the import helper.");
        return;
    }
    script.close();
    const auto python = QStandardPaths::findExecutable("python3");
    if (python.isEmpty()) {
        finish("Python 3 is required to import packs.");
        return;
    }

    auto *process = new QProcess(this);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    auto timedOut = std::make_shared<bool>(false);
    connect(timeout, &QTimer::timeout, this, [process, timedOut] {
        *timedOut = true;
        process->kill();
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            finish("Cannot start the import helper.");
        }
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process, output, timedOut](int code, QProcess::ExitStatus status) {
        const auto stdout = QString::fromUtf8(process->readAllStandardOutput());
        const auto stderr = QString::fromUtf8(process->readAllStandardError());
        process->deleteLater();
        if (*timedOut) {
            finish("Import timed out.");
            return;
        }
        QJsonObject result;
        for (const auto &line : stdout.split('\n', Qt::SkipEmptyParts)) {
            const auto doc = QJsonDocument::fromJson(line.toUtf8());
            if (doc.isObject()) result = doc.object();
        }
        if (code != 0 || status != QProcess::NormalExit || !result["ok"].toBool()) {
            auto error = result["error"].toString();
            if (error.isEmpty()) error = stderr.trimmed();
            finish(error.isEmpty() ? "The pack could not be imported." : error.left(512));
            return;
        }
        const auto id = result["id"].toString();
        if (!validId(id) || !id.startsWith("custom-")) {
            finish("The pack returned an invalid identity.");
            return;
        }
        QFile metadata(output + "/pack.json");
        if (!metadata.open(QIODevice::ReadOnly) || metadata.size() > 4096) {
            finish("The pack returned invalid metadata.");
            return;
        }
        const auto meta = QJsonDocument::fromJson(metadata.readAll()).object();
        metadata.close();
        if (meta["id"].toString() != id || meta["name"].toString().isEmpty()) {
            finish("The pack returned invalid metadata.");
            return;
        }
        QFile wav(output + "/sound.wav");
        QFile keys(output + "/keys.json");
        Mixer check;
        if (!wav.open(QIODevice::ReadOnly) || wav.size() > Mixer::MaxWavBytes
            || !keys.open(QIODevice::ReadOnly) || keys.size() > 65536) {
            finish("The pack produced unreadable audio.");
            return;
        }
        const auto mapping = QJsonDocument::fromJson(keys.readAll()).object();
        keys.close();
        if (!check.reset(Mixer::decode(wav.readAll()), mapping)) {
            finish("The pack produced invalid audio or key mappings.");
            return;
        }
        wav.close();
        const auto destination = directory + "/" + id;
        const QFileInfo existing(destination);
        if (existing.exists() || existing.isSymLink()) {
            bool identical = existing.isDir() && !existing.isSymLink();
            for (const auto &name : {"sound.wav", "keys.json", "pack.json"}) {
                if (!identical) break;
                const QFileInfo entry(destination + "/" + name);
                QFile installedFile(entry.filePath());
                QFile stagedFile(output + "/" + name);
                identical = entry.isFile() && !entry.isSymLink()
                    && installedFile.open(QIODevice::ReadOnly)
                    && stagedFile.open(QIODevice::ReadOnly)
                    && installedFile.size() == stagedFile.size()
                    && installedFile.readAll() == stagedFile.readAll()
                    && installedFile.error() == QFile::NoError
                    && stagedFile.error() == QFile::NoError;
            }
            // Preserve existing data, but never report a damaged copy as installed.
            finish(identical ? QString() :
                QString("An existing pack conflicts with this import (%1). "
                        "Move it out of the sounds directory and try again. "
                        "No existing files were changed.").arg(id));
            return;
        }
        if (!QDir().rename(output, destination)) {
            finish("Cannot install the pack. Check disk space and existing files.");
            return;
        }
        finish();
        emit installed(id);
    });

    const auto codes = QJsonDocument(Keymap::codes()).toJson(QJsonDocument::Compact);
    process->start(python, {temporary->filePath("import-pack.py"), info.absoluteFilePath(), output,
                            QString::fromUtf8(codes),
                            QString::number(QCoreApplication::applicationPid())});
    timeout->start(180000);
}

void Packs::fetch(const QUrl &url, const QByteArray &hash, qint64 limit,
                  std::function<void(QByteArray)> done) {
    QNetworkRequest request(url);
    request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    auto *reply = network.get(request);
    reply->setReadBufferSize(limit + 1);
    auto bytes = std::make_shared<QByteArray>();
    auto *deadline = new QTimer(reply);
    deadline->setSingleShot(true);
    connect(deadline, &QTimer::timeout, reply, &QNetworkReply::abort);
    deadline->start(45000);
    connect(reply, &QNetworkReply::readyRead, this, [reply, bytes, limit] {
        bytes->append(reply->readAll());
        if (bytes->size() > limit) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, bytes, hash, limit, done] {
        bytes->append(reply->readAll());
        const bool ok = reply->error() == QNetworkReply::NoError
            && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200
            && bytes->size() <= limit
            && QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256).toHex() == hash;
        reply->deleteLater();
        if (!ok) { finish("Download failed or checksum did not match. Try again."); return; }
        done(std::move(*bytes));
    });
}

void Packs::convert(const QByteArray &audio, const QJsonObject &keys, const QJsonObject &entry) {
    const auto source = temporary->filePath("source.ogg");
    QFile file(source);
    if (!file.open(QIODevice::WriteOnly) || file.write(audio) != audio.size()) {
        finish("Cannot save downloaded sound."); return;
    }
    file.close();
    const auto output = temporary->filePath("sound.wav");
    const auto id = entry["id"].toString();
    auto *process = new QProcess(this);
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, &QProcess::kill);
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            process->deleteLater();
            finish("Cannot start ffmpeg. Install ffmpeg and try again.");
        }
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process, output, source, id, keys](int code, QProcess::ExitStatus status) {
        process->deleteLater();
        QFile wav(output);
        if (code != 0 || status != QProcess::NormalExit || !wav.open(QIODevice::ReadOnly)
            || wav.size() < 44 || wav.size() > Mixer::MaxWavBytes) {
            finish("Sound conversion failed. Check ffmpeg and try again."); return;
        }
        Mixer check;
        if (!check.reset(Mixer::decode(wav.readAll()), keys)) {
            finish("Sound does not match its key mapping."); return;
        }
        wav.close();
        QFile metadata(temporary->filePath("keys.json"));
        const auto json = QJsonDocument(keys).toJson(QJsonDocument::Compact);
        if (!metadata.open(QIODevice::WriteOnly) || metadata.write(json) != json.size()) {
            finish("Cannot save key mapping."); return;
        }
        metadata.close();
        QFile::remove(source);
        // Publish the PCM and mapping together; a failed upgrade leaves the legacy sound intact.
        if (!QDir().rename(temporary->path(), directory + "/" + id)) {
            finish("Cannot install sound pack. Check disk space and existing pack directory."); return;
        }
        temporary->setAutoRemove(false);
        finish();
        emit installed(id);
    });
    process->start("ffmpeg", {"-nostdin", "-v", "error", "-y", "-protocol_whitelist", "file",
                            "-i", source, "-t", "120", "-ac", "1",
                            "-ar", "48000", "-c:a", "pcm_s16le", output});
    timeout->start(15000);
}
