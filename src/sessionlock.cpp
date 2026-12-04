#include "sessionlock.h"
#include "lock-notify-client.h"
#include <QSocketNotifier>
#include <wayland-client.h>
#include <cerrno>
#include <cstring>

SessionLock::SessionLock(QObject *parent, bool watch) : QObject(parent) {
    reconnect.setSingleShot(true);
    reconnect.setInterval(2000);
    connect(&reconnect, &QTimer::timeout, this, &SessionLock::connectDisplay);
    if (watch) QTimer::singleShot(0, this, &SessionLock::connectDisplay);
}

SessionLock::~SessionLock() { clear(); }

void SessionLock::setState(State state) {
    if (current == state) return;
    current = state;
    emit changed();
}

void SessionLock::clear() {
    delete reader; reader = nullptr;
    delete writer; writer = nullptr;
    if (initialSync) wl_callback_destroy(initialSync);
    if (registrySync) wl_callback_destroy(registrySync);
    if (notification) hyprland_lock_notification_v1_destroy(notification);
    if (manager) hyprland_lock_notifier_v1_destroy(manager);
    if (registry) wl_registry_destroy(registry);
    if (display) wl_display_disconnect(display);
    display = nullptr; registry = nullptr; registrySync = nullptr; initialSync = nullptr;
    manager = nullptr; notification = nullptr; managerName = 0;
}

void SessionLock::retry() {
    setState(Unknown);
    clear();
    reconnect.start();
}

void SessionLock::flush() {
    if (wl_display_flush(display) < 0) {
        if (errno == EAGAIN) writer->setEnabled(true);
        else retry();
    } else writer->setEnabled(false);
}

void SessionLock::connectDisplay() {
    clear();
    display = wl_display_connect(nullptr);
    if (!display) { reconnect.start(); return; }
    reader = new QSocketNotifier(wl_display_get_fd(display), QSocketNotifier::Read, this);
    writer = new QSocketNotifier(wl_display_get_fd(display), QSocketNotifier::Write, this);
    writer->setEnabled(false);
    connect(writer, &QSocketNotifier::activated, this, [this] { flush(); });
    connect(reader, &QSocketNotifier::activated, this, [this] {
        if (wl_display_dispatch(display) < 0) retry();
        else flush();
    });
    registry = wl_display_get_registry(display);
    static const wl_registry_listener listener{global, removed};
    wl_registry_add_listener(registry, &listener, this);
    registrySync = wl_display_sync(display);
    static const wl_callback_listener ready{registryReady};
    wl_callback_add_listener(registrySync, &ready, this);
    flush();
}

void SessionLock::global(void *data, wl_registry *registry, uint32_t name,
                         const char *interface, uint32_t) {
    auto *self = static_cast<SessionLock *>(data);
    if (std::strcmp(interface, hyprland_lock_notifier_v1_interface.name) || self->manager) return;
    self->managerName = name;
    self->manager = static_cast<hyprland_lock_notifier_v1 *>(
        wl_registry_bind(registry, name, &hyprland_lock_notifier_v1_interface, 1));
    self->notification = hyprland_lock_notifier_v1_get_lock_notification(self->manager);
    static const hyprland_lock_notification_v1_listener listener{locked, unlocked};
    hyprland_lock_notification_v1_add_listener(self->notification, &listener, self);
    // An already-locked compositor sends locked before this barrier. No initial unlocked
    // event exists in this protocol, so only the barrier may establish an unlocked start.
    self->initialSync = wl_display_sync(self->display);
    static const wl_callback_listener ready{initialReady};
    wl_callback_add_listener(self->initialSync, &ready, self);
}

void SessionLock::removed(void *data, wl_registry *, uint32_t name) {
    auto *self = static_cast<SessionLock *>(data);
    if (name != self->managerName) return;
    self->managerName = 0;
    self->setState(Unknown);
    QMetaObject::invokeMethod(self, &SessionLock::retry, Qt::QueuedConnection);
}

void SessionLock::registryReady(void *data, wl_callback *callback, uint32_t) {
    auto *self = static_cast<SessionLock *>(data);
    self->registrySync = nullptr;
    wl_callback_destroy(callback);
    if (!self->manager) {
        self->setState(Unknown);
        QMetaObject::invokeMethod(self, &SessionLock::retry, Qt::QueuedConnection);
    }
}

void SessionLock::initialReady(void *data, wl_callback *callback, uint32_t) {
    auto *self = static_cast<SessionLock *>(data);
    self->initialSync = nullptr;
    wl_callback_destroy(callback);
    if (self->current == Unknown && self->managerName) self->setState(Unlocked);
}

void SessionLock::locked(void *data, hyprland_lock_notification_v1 *) {
    static_cast<SessionLock *>(data)->setState(Locked);
}

void SessionLock::unlocked(void *data, hyprland_lock_notification_v1 *) {
    auto *self = static_cast<SessionLock *>(data);
    if (self->managerName) self->setState(Unlocked);
}
