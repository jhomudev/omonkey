#include "engine.h"
#include <QCoreApplication>
#include <QDir>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <unistd.h>

static constexpr int MaxRequest = 16384;
static constexpr int MaxImportPath = 2048;

static int print(const QJsonObject &object) {
    QTextStream(stdout) << QJsonDocument(object).toJson(QJsonDocument::Compact) << Qt::endl;
    return object["ok"].toBool() ? 0 : 1;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    app.setApplicationName("omonkey");
    app.setApplicationVersion("0.3.0");
    auto args = app.arguments().mid(1);
    args.removeAll("--json");
    if (args.isEmpty() || args == QStringList{"--help"}) {
        QTextStream(stdout) << "Omonkey 0.3.0\n"
            "Usage: omonkey daemon | status | on | off | toggle | select <id> | "
            "download <id> | import [path] | volume <0-100> | preview [id] | "
            "rename <id> <name> | remove <id> | keyboard <all|device-id> | favorite <id> <on|off> | "
            "release-sounds <on|off>\n"
            "All control commands return JSON. import [path] waits only with a path.\n"
            "If import <path> times out waiting for a reply, it exits 1 without resubmitting.\n"
            "Use import-status <importId> for an import outcome, status for overall health.\n";
        return 0;
    }
    const auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) return print({{"ok", false}, {"error", "No user runtime directory."}});
    const auto socketName = runtime + "/omonkey-" + QString::number(getuid()) + ".sock";
    if (args != QStringList{"daemon"}) {
        const auto send = [&](const QStringList &command, int timeoutMs) -> QJsonObject {
            QLocalSocket socket;
            socket.connectToServer(socketName);
            if (!socket.waitForConnected(1500))
                return {{"ok", false}, {"error", "Omonkey is not running. Start omonkey.service."}};
            QJsonArray request;
            for (const auto &arg : command) request.append(arg);
            socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
            socket.flush();
            QDeadlineTimer deadline(timeoutMs);
            QByteArray response;
            while (!response.contains('\n') && !deadline.hasExpired()) {
                response += socket.readAll();
                if (response.size() > 262144) break;
                if (!response.contains('\n') && !socket.waitForReadyRead(deadline.remainingTime())) break;
            }
            response += socket.readAll();
            const bool pathImport = command.value(0) == "import" && command.size() == 2;
            if ((pathImport || command.value(0) == "import-status") && !response.contains('\n')
                && (deadline.hasExpired() || socket.error() == QLocalSocket::SocketTimeoutError))
                return {{"ok", false}, {"error", "Timed out waiting for import."}};
            if (pathImport && !response.contains('\n')) return {};
            return QJsonDocument::fromJson(response).object();
        };

        const bool importing = args.value(0) == "import";
        if (importing && args.size() == 2) {
            if (args[1].isEmpty())
                return print({{"ok", false}, {"error", "The import path is empty."}});
            QString path = args[1];
            if (path.startsWith("~/")) path = QDir::homePath() + path.mid(1);
            path = QFileInfo(path).absoluteFilePath();
            if (path.size() > MaxImportPath)
                return print({{"ok", false}, {"error", "The import path is too long."}});
            args[1] = path;
        }
        auto object = send(args, 3000);
        if (object.isEmpty()) return print({{"ok", false}, {"error", "Invalid daemon response."}});
        // An explicit path blocks until conversion finishes; the panel's
        // chooser-driven import stays asynchronous so its UI keeps responding.
        if (importing && args.size() == 2 && object["ok"].toBool()) {
            const bool legacy = !object.contains("importId");
            const auto id = object["importId"].toString();
            const QStringList poll = legacy ? QStringList{"status"} : QStringList{"import-status", id};
            QDeadlineTimer deadline(180000);
            while (legacy ? object["busy"].toBool() : object["ok"].toBool() && object["importing"].toBool()) {
                if (!legacy && id.isEmpty()) return print({{"ok", false}, {"error", "Missing daemon import identity."}});
                QThread::msleep(150);
                if (deadline.hasExpired())
                    return print({{"ok", false}, {"error", "Timed out waiting for import."}});
                object = send(poll, qMin<qint64>(3000, deadline.remainingTime()));
                if (object.isEmpty())
                    return print({{"ok", false}, {"error", "Lost contact with Omonkey during import."}});
                if (!legacy && object["ok"].toBool() && (object["importId"].toString() != id || !object["importing"].isBool()))
                    return print({{"ok", false}, {"error", "Invalid daemon import result."}});
            }
        }
        return print(object);
    }
    QLockFile lock(socketName + ".lock");
    if (!lock.tryLock(0))
        return print({{"ok", false}, {"error", "Omonkey is already running."}});
    QLocalServer::removeServer(socketName);
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server.listen(socketName))
        return print({{"ok", false}, {"error", server.errorString()}});
    Engine engine(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    print(engine.status());
    QObject::connect(&server, &QLocalServer::newConnection, &app, [&] {
        while (server.hasPendingConnections()) {
            auto *socket = server.nextPendingConnection();
            socket->setReadBufferSize(MaxRequest + 1);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QTimer::singleShot(5000, socket, [socket] { socket->disconnectFromServer(); });
            QObject::connect(socket, &QLocalSocket::readyRead, &engine, [socket, &engine] {
                if (socket->property("handled").toBool()) return;
                if (socket->bytesAvailable() > MaxRequest) { socket->abort(); return; }
                if (!socket->canReadLine()) return;
                socket->setProperty("handled", true);
                const auto doc = QJsonDocument::fromJson(socket->readLine(MaxRequest + 1));
                const auto action = doc.isArray() && !doc.array().isEmpty()
                    ? doc.array().first().toString() : QString();
                const int maxArg = action == "import" ? MaxImportPath
                    : action == "keyboard" ? 256 : action == "rename" ? 80 : 64;
                QStringList args;
                bool valid = doc.isArray() && doc.array().size() <=
                    ((action == "rename" || action == "favorite") ? 3 : 2);
                for (const auto &arg : doc.array()) {
                    valid &= arg.isString() && arg.toString().size() <= maxArg;
                    args << arg.toString();
                }
                const auto result = valid ? engine.command(args)
                    : QJsonObject{{"ok", false}, {"error", "Invalid request."}};
                socket->write(QJsonDocument(result).toJson(QJsonDocument::Compact) + '\n');
                socket->disconnectFromServer();
            });
        }
    });
    return app.exec();
}
