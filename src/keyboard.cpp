#include "keyboard.h"
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSocketNotifier>
#include <libevdev/libevdev.h>
#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>

Keyboard::Keyboard(QObject *parent) : QObject(parent) {
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this,
            [this] { if (active) scan(); });
}

Keyboard::~Keyboard() { stop(); }

bool Keyboard::validSelection(const QString &id) {
    static const QRegularExpression pattern(
        "\\Aby-(?:id|path)/[A-Za-z0-9_.:+-]{1,200}-event-kbd\\z");
    return id == "all" || pattern.match(id).hasMatch();
}

QString Keyboard::devicePath(const QString &id, const QString &inputRoot) {
    if (id == "all" || !validSelection(id)) return {};
    const auto path = QFileInfo(inputRoot + "/" + id).canonicalFilePath();
    const auto root = QDir(inputRoot).canonicalPath();
    static const QRegularExpression event("\\Aevent[0-9]+\\z");
    if (root.isEmpty() || !path.startsWith(root + "/")
        || !event.match(path.mid(root.size() + 1)).hasMatch()) return {};
    return path;
}

QJsonArray Keyboard::available(const QString &inputRoot, const QString &sysRoot) {
    QJsonArray rows;
    QSet<QString> seen;
    for (const auto &folder : {"by-id", "by-path"}) {
        const auto entries = QDir(inputRoot + "/" + folder).entryList(
            {"*-event-kbd"}, QDir::Files | QDir::System, QDir::Name);
        for (const auto &entry : entries) {
            const auto id = QString(folder) + "/" + entry;
            const auto path = devicePath(id, inputRoot);
            if (path.isEmpty() || seen.contains(path)) continue;
            seen.insert(path);
            QFile label(sysRoot + "/" + QFileInfo(path).fileName() + "/device/name");
            QString name;
            if (label.open(QIODevice::ReadOnly)) {
                const auto text = QString::fromUtf8(label.read(256)).trimmed();
                for (const auto c : text) if (c.isPrint()) name.append(c);
            }
            rows.append(QJsonObject{{"id", id}, {"name", name.isEmpty() ? entry : name}});
        }
    }
    return rows;
}

void Keyboard::select(const QString &id) {
    stop();
    selected = id;
}

bool Keyboard::isPress(unsigned type, unsigned code, int value) {
    return type == EV_KEY && code > KEY_RESERVED && code < BTN_MISC && value == 1;
}

int Keyboard::transition(unsigned type, unsigned code, int value, std::bitset<256> &held) {
    if (type != EV_KEY || code == KEY_RESERVED || code >= held.size()
        || (value != 0 && value != 1)) return -1;
    if (value == 1) {
        if (held.test(code)) return -1;
        held.set(code);
        return 1;
    }
    if (!held.test(code)) return -1;
    held.reset(code);
    return 0;
}

bool Keyboard::start() {
    active = true;
    if (watcher.directories().isEmpty()) watcher.addPath("/dev/input");
    scan();
    if (devices.empty() && selected == "all") {
        stop();
        return false;
    }
    return true;
}

void Keyboard::stop() {
    active = false;
    for (auto &device : devices) {
        delete device.notifier;
        libevdev_free(device.evdev);
        ::close(device.fd);
    }
    devices.clear();
    if (!watcher.directories().isEmpty()) watcher.removePaths(watcher.directories());
    emit changed();
}

void Keyboard::scan() {
    for (const auto &folder : {"/dev/input", "/dev/input/by-id", "/dev/input/by-path"})
        if (!watcher.directories().contains(folder) && QDir(folder).exists()) watcher.addPath(folder);
    const auto names = QDir("/dev/input").entryList({"event*"}, QDir::System);
    const auto wanted = devicePath(selected);
    for (auto it = devices.begin(); it != devices.end();) {
        if (QFileInfo::exists(it->path) && it->notifier->isEnabled()
            && (selected == "all" || it->path == wanted)) { ++it; continue; }
        it->notifier->deleteLater();
        libevdev_free(it->evdev);
        ::close(it->fd);
        it = devices.erase(it);
    }
    bool denied = false;
    for (const auto &name : names) {
        const auto path = "/dev/input/" + name;
        if (selected != "all" && path != wanted) continue;
        bool found = false;
        for (const auto &device : devices) found |= device.path == path;
        if (found) continue;
        const int fd = ::open(qPrintable(path), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) { denied |= errno == EACCES; continue; }
        libevdev *evdev = nullptr;
        if (libevdev_new_from_fd(fd, &evdev) < 0) { ::close(fd); continue; }
        // A mouse or a power button can advertise EV_KEY without being a keyboard.
        if (!libevdev_has_event_code(evdev, EV_KEY, KEY_A)
            || !libevdev_has_event_code(evdev, EV_KEY, KEY_ENTER)) {
            libevdev_free(evdev);
            ::close(fd);
            continue;
        }
        auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        devices.push_back({path, fd, evdev, notifier});
        connect(notifier, &QSocketNotifier::activated, this, [this, fd] { drain(fd); });
    }
    lastError = devices.empty()
        ? (denied ? "Keyboard access denied. Grant read access to keyboard input devices, then sign in again."
                  : selected == "all" ? "No readable keyboard found. Connect a keyboard and try again."
                      : "Waiting for the selected keyboard. No other keyboard is captured.")
        : QString();
    emit changed();
}

void Keyboard::drain(int fd) {
    for (auto &device : devices) {
        if (device.fd != fd) continue;
        input_event event{};
        int result = -EAGAIN;
        unsigned flags = device.syncing ? LIBEVDEV_READ_FLAG_SYNC : LIBEVDEV_READ_FLAG_NORMAL;
        int budget = 256;
        while (budget-- > 0 &&
               (result = libevdev_next_event(device.evdev, flags, &event)) >= 0) {
            if (result == LIBEVDEV_READ_STATUS_SYNC) {
                device.held.reset();
                device.syncing = true;
                flags = LIBEVDEV_READ_FLAG_SYNC;
                continue;
            }
            // Never replay lost events; synchronization only updates libevdev's state.
            if (flags == LIBEVDEV_READ_FLAG_NORMAL) {
                const int action = transition(event.type, event.code, event.value, device.held);
                if (action == 1) emit pressed(event.code);
                else if (action == 0) emit released(event.code);
            }
        }
        if (flags == LIBEVDEV_READ_FLAG_SYNC && result == -EAGAIN) {
            device.syncing = false;
            QMetaObject::invokeMethod(this, [this, fd] { drain(fd); }, Qt::QueuedConnection);
        } else if (budget < 0)
            QMetaObject::invokeMethod(this, [this, fd] { drain(fd); }, Qt::QueuedConnection);
        if (result == -ENODEV) {
            device.notifier->setEnabled(false);
            QMetaObject::invokeMethod(this, [this] { scan(); }, Qt::QueuedConnection);
        }
        return;
    }
}
