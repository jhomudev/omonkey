#pragma once

#include <QObject>
#include <QFileSystemWatcher>
#include <QStringList>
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
    QFileSystemWatcher watcher;
    std::vector<Device> devices;
};
