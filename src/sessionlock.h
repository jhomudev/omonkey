#pragma once

#include <QObject>
#include <QTimer>
#include <cstdint>

struct wl_display;
struct wl_registry;
struct wl_callback;
struct hyprland_lock_notifier_v1;
struct hyprland_lock_notification_v1;
class QSocketNotifier;

class SessionLock final : public QObject {
    Q_OBJECT
public:
    enum State { Unknown, Unlocked, Locked };
    explicit SessionLock(QObject *parent = nullptr, bool watch = true);
    ~SessionLock() override;
    State state() const { return current; }
    void setState(State state);
signals:
    void changed();
private:
    void connectDisplay();
    void clear();
    void retry();
    void flush();
    static void global(void *, wl_registry *, uint32_t, const char *, uint32_t);
    static void removed(void *, wl_registry *, uint32_t);
    static void registryReady(void *, wl_callback *, uint32_t);
    static void initialReady(void *, wl_callback *, uint32_t);
    static void locked(void *, hyprland_lock_notification_v1 *);
    static void unlocked(void *, hyprland_lock_notification_v1 *);
    State current = Unknown;
    QTimer reconnect;
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_callback *registrySync = nullptr;
    wl_callback *initialSync = nullptr;
    hyprland_lock_notifier_v1 *manager = nullptr;
    hyprland_lock_notification_v1 *notification = nullptr;
    QSocketNotifier *reader = nullptr;
    QSocketNotifier *writer = nullptr;
    uint32_t managerName = 0;
};
