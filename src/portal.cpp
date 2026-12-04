#include "portal.h"
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QRandomGenerator>
#include <QUrl>

namespace {
// The portal serialises filters as a(sa(us)): (name, [(type, pattern)]).
struct Rule {
    uint type;
    QString pattern;
};
using Rules = QList<Rule>;
struct Filter {
    QString name;
    Rules rules;
};
using Filters = QList<Filter>;

QDBusArgument &operator<<(QDBusArgument &argument, const Rule &rule) {
    argument.beginStructure();
    argument << rule.type << rule.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, Rule &rule) {
    argument.beginStructure();
    argument >> rule.type >> rule.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const Filter &filter) {
    argument.beginStructure();
    argument << filter.name << filter.rules;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, Filter &filter) {
    argument.beginStructure();
    argument >> filter.name >> filter.rules;
    argument.endStructure();
    return argument;
}

void registerTypes() {
    static const bool done = [] {
        qDBusRegisterMetaType<Rule>();
        qDBusRegisterMetaType<Rules>();
        qDBusRegisterMetaType<Filter>();
        qDBusRegisterMetaType<Filters>();
        return true;
    }();
    Q_UNUSED(done);
}

Filters packFilters() {
    return {
        {QCoreApplication::translate("Portal", "Mechvibes packs"),
         {{0, QStringLiteral("*.zip")}, {0, QStringLiteral("*.json")}}},
        {QCoreApplication::translate("Portal", "All files"), {{0, QStringLiteral("*")}}},
    };
}
} // namespace

Portal::Portal(QObject *parent) : QObject(parent) {
    registerTypes();
}

Portal::~Portal() {
    clear();
}

void Portal::openFile(const QString &title) {
    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Import"));
    options.insert(QStringLiteral("modal"), false);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("directory"), false);
    options.insert(QStringLiteral("filters"), QVariant::fromValue(packFilters()));
    request(QStringLiteral("OpenFile"), title, options);
}

void Portal::request(const QString &method, const QString &title, QVariantMap options) {
    if (active) clear();
    const auto bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        emit failed(tr("The desktop portal is unavailable."));
        return;
    }

    const QString token = QStringLiteral("omonkey_%1").arg(QRandomGenerator::global()->generate());
    options.insert(QStringLiteral("handle_token"), token);
    QString sender = bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString predicted =
        QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    if (!listen(predicted)) {
        emit failed(tr("Could not listen for the file chooser."));
        return;
    }

    active = true;
    const int current = ++generation;
    QDBusMessage call = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.portal.Desktop"),
        QStringLiteral("/org/freedesktop/portal/desktop"),
        QStringLiteral("org.freedesktop.portal.FileChooser"), method);
    call << QString() << title << options;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 30000), this);
    pending = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, current] {
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (pending == watcher) pending = nullptr;
        if (current != generation || !active) return;
        if (reply.isError()) {
            const auto error = reply.error().message();
            clear();
            emit failed(tr("The file chooser failed: %1").arg(error));
            return;
        }
        // Older portals may return a different path than handle_token predicts.
        const auto actual = reply.value().path();
        if (actual.isEmpty() || actual == pendingPath) return;
        QDBusConnection::sessionBus().disconnect(
            QStringLiteral("org.freedesktop.portal.Desktop"), pendingPath,
            QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
            this, SLOT(handleResponse(uint,QVariantMap)));
        if (!listen(actual)) {
            clear();
            emit failed(tr("Could not listen for the file chooser."));
        }
    });
}

bool Portal::listen(const QString &path) {
    pendingPath = path;
    return QDBusConnection::sessionBus().connect(
        QStringLiteral("org.freedesktop.portal.Desktop"), path,
        QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
        this, SLOT(handleResponse(uint,QVariantMap)));
}

void Portal::handleResponse(uint response, const QVariantMap &results) {
    if (!active) return;
    clear();
    if (response != 0) {
        emit cancelled();
        return;
    }
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (uris.isEmpty()) {
        emit cancelled();
        return;
    }
    const QUrl url(uris.first());
    if (!url.isLocalFile()) {
        emit failed(tr("The selected file is not local."));
        return;
    }
    emit selected(url.toLocalFile());
}

void Portal::clear() {
    active = false;
    ++generation;
    if (pending) {
        pending->deleteLater();
        pending = nullptr;
    }
    if (!pendingPath.isEmpty()) {
        QDBusConnection::sessionBus().disconnect(
            QStringLiteral("org.freedesktop.portal.Desktop"), pendingPath,
            QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
            this, SLOT(handleResponse(uint,QVariantMap)));
        pendingPath.clear();
    }
}
