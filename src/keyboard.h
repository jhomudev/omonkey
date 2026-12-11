#pragma once

#include <QObject>
#include <QFileSystemWatcher>
#include <QStringList>
#include <QJsonArray>
#include <vector>
#include <bitset>

struct libevdev;
class QSocketNotifier;

class Keyboard final : public QObject {
    Q_OBJECT
public:
    explicit Keyboard(QObject *parent = nullptr);
    ~Keyboard() override;
    bool start();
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
    struct Device {
        QString path;
        int fd;
        libevdev *evdev;
        QSocketNotifier *notifier;
        bool syncing = false;
        std::bitset<256> held{};
    };
    void scan();
    void drain(int fd);
    bool active = false;
    QString lastError;
    QString selected = "all";
    QFileSystemWatcher watcher;
    std::vector<Device> devices;
};
