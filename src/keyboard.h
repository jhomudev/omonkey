#pragma once

#include <QObject>
#include <QFileSystemWatcher>
#include <QStringList>
#include <QJsonArray>
#include <vector>
#include <bitset>
#include <functional>

struct libevdev;
struct input_event;
class QSocketNotifier;

class Keyboard final : public QObject {
    Q_OBJECT
public:
    explicit Keyboard(QObject *parent = nullptr);
    ~Keyboard() override;
    bool start(bool resumeAllWatcher = false);
    bool checkReadable();
    void stop();
    int count() const { return int(devices.size()); }
    QString error() const { return lastError; }
    QString selection() const { return selected; }
    void select(const QString &id);
    static bool validSelection(const QString &id);
    static QString devicePath(const QString &id, const QString &inputRoot = "/dev/input");
    static QJsonArray available(const QString &inputRoot = "/dev/input",
                                const QString &sysRoot = "/sys/class/input");
    static bool isPress(unsigned type, unsigned code, int value);
    static int transition(unsigned type, unsigned code, int value, std::bitset<256> &held);
signals:
    void pressed(unsigned key);
    void released(unsigned key);
    void changed();
private:
    friend class OmonkeyTests;
    Keyboard(QObject *parent, const QString &inputRoot);

    struct Device {
        QString path;
        quint64 id;
        int fd;
        libevdev *evdev;
        QSocketNotifier *notifier;
        bool syncing = false;
        std::bitset<256> held{};
    };
    void scan(quint64 generation);
    void queueScan();
    bool discover(const QString &wanted, bool probeOnly);
    void attachDevice(const QString &path, int fd, libevdev *evdev);
    std::function<int(libevdev *, unsigned, input_event *)> readEvent;
    static void closeDevice(Device &device);
    Device *activeDevice(quint64 id);
    void drain(quint64 id);
    QString inputRoot;
    bool active = false;
    quint64 generation = 0;
    quint64 nextDeviceId = 0;
    QMetaObject::Connection watchConnection;
    QString lastError;
    QString selected = "all";
    QFileSystemWatcher watcher;
    std::vector<Device> devices;
};
