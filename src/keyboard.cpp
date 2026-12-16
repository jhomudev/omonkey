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

Keyboard::Keyboard(QObject *parent) : Keyboard(parent, QStringLiteral("/dev/input")) {}

Keyboard::Keyboard(QObject *parent, const QString &inputRoot) : QObject(parent), readEvent(libevdev_next_event), inputRoot(inputRoot) {}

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
            const auto device = sysRoot + "/" + QFileInfo(path).fileName() + "/device/";
            QFile keys(device + "capabilities/key");
            if (!keys.open(QIODevice::ReadOnly)) continue;
            // Sysfs prints the least significant bitmap word last on both 32- and 64-bit kernels.
            const auto bitmap = keys.readAll().trimmed();
            const auto low = bitmap.mid(bitmap.lastIndexOf(' ') + 1).toULongLong(nullptr, 16);
            constexpr auto required = (1ULL << KEY_A) | (1ULL << KEY_ENTER);
            if ((low & required) != required) continue;
            QFile label(device + "name");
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

bool Keyboard::start(bool resumeAllWatcher) {
    const auto current = generation;
    if (!active) {
        active = true;
        watchConnection = connect(&watcher, &QFileSystemWatcher::directoryChanged, this,
                                  [this, current] { scan(current); });
    }
    if (watcher.directories().isEmpty()) watcher.addPath(inputRoot);
    scan(current);
    // A changed() listener can stop or replace this capture during the scan.
    if (!active || current != generation) return false;
    if (devices.empty() && selected == "all" && !resumeAllWatcher) {
        stop();
        return false;
    }
    return true;
}

void Keyboard::stop() {
    active = false;
    ++generation;
    disconnect(watchConnection);
    for (auto &device : devices) closeDevice(device);
    devices.clear();
    if (!watcher.directories().isEmpty()) watcher.removePaths(watcher.directories());
    emit changed();
}

void Keyboard::queueScan() {
    const auto current = generation;
    QMetaObject::invokeMethod(this, [this, current] { scan(current); }, Qt::QueuedConnection);
}

void Keyboard::scan(quint64 current) {
    if (!active || current != generation) return;
    for (const auto &folder : {inputRoot, inputRoot + "/by-id", inputRoot + "/by-path"})
        if (!watcher.directories().contains(folder) && QDir(folder).exists()) watcher.addPath(folder);
    const auto wanted = devicePath(selected, inputRoot);
    for (auto it = devices.begin(); it != devices.end();) {
        if (QFileInfo::exists(it->path) && it->notifier->isEnabled()
            && (selected == "all" || it->path == wanted)) { ++it; continue; }
        closeDevice(*it);
        it = devices.erase(it);
    }
    discover(wanted, false);
    emit changed();
}

bool Keyboard::checkReadable() {
    return selected != "all" || !devices.empty() || discover({}, true);
}

bool Keyboard::discover(const QString &wanted, bool probeOnly) {
    const auto names = QDir(inputRoot).entryList({"event*"}, QDir::System);
    bool denied = false;
    for (const auto &name : names) {
        const auto path = inputRoot + "/" + name;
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
        if (probeOnly) {
            libevdev_free(evdev);
            ::close(fd);
            lastError.clear();
            return true;
        }
        attachDevice(path, fd, evdev);
    }
    lastError = devices.empty()
        ? (denied ? "Keyboard access denied. Grant read access to keyboard input devices, then sign in again."
                  : selected == "all" ? "No readable keyboard found. Connect a keyboard and try again."
                      : "Waiting for the selected keyboard. No other keyboard is captured.")
        : QString();
    return !devices.empty();
}

void Keyboard::attachDevice(const QString &path, int fd, libevdev *evdev) {
    auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    // A replacement device can be assigned the same file descriptor.
    const auto id = ++nextDeviceId;
    devices.push_back({path, id, fd, evdev, notifier});
    connect(notifier, &QSocketNotifier::activated, this, [this, id] { drain(id); });
}

void Keyboard::closeDevice(Device &device) {
    device.notifier->setEnabled(false);
    // A stop from a key signal can run inside the notifier's activation.
    device.notifier->deleteLater();
    libevdev_free(device.evdev);
    ::close(device.fd);
}

Keyboard::Device *Keyboard::activeDevice(quint64 id) {
    if (!active) return nullptr;
    for (auto &device : devices)
        if (device.id == id && device.notifier->isEnabled()) return &device;
    return nullptr;
}

void Keyboard::drain(quint64 id) {
    auto *device = activeDevice(id);
    if (!device) return;
    input_event event{};
    int result = -EAGAIN;
    unsigned flags = device->syncing ? LIBEVDEV_READ_FLAG_SYNC : LIBEVDEV_READ_FLAG_NORMAL;
    int budget = 256;
    while (budget-- > 0 &&
           (result = readEvent(device->evdev, flags, &event)) >= 0) {
        if (result == LIBEVDEV_READ_STATUS_SYNC) {
            device->held.reset();
            device->syncing = true;
            flags = LIBEVDEV_READ_FLAG_SYNC;
            continue;
        }
        // Never replay lost events; synchronization only updates libevdev's state.
        if (flags == LIBEVDEV_READ_FLAG_NORMAL) {
            const int action = transition(event.type, event.code, event.value, device->held);
            if (action == 1) emit pressed(event.code);
            else if (action == 0) emit released(event.code);
            else continue;
            // Signal handlers can stop capture or change the device list.
            device = activeDevice(id);
            if (!device) return;
        }
    }
    const bool synced = flags == LIBEVDEV_READ_FLAG_SYNC && result == -EAGAIN;
    if (synced) device->syncing = false;
    if (synced || budget < 0)
        QMetaObject::invokeMethod(this, [this, id] { drain(id); }, Qt::QueuedConnection);
    if (result == -ENODEV) {
        device->notifier->setEnabled(false);
        queueScan();
    }
}
