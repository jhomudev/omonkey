#pragma once

#include "lock-notify-server.h"
#include <wayland-server.h>
#include <thread>
#include <unistd.h>
#include <fcntl.h>
#include <stdexcept>

// A real Wayland wire-protocol fixture; never locks the user's compositor.
class LockServer {
public:
    explicit LockServer(bool initiallyLocked) : locked(initiallyLocked) {
        display = wl_display_create();
        if (!display || pipe2(pipe, O_CLOEXEC | O_NONBLOCK) < 0)
            throw std::runtime_error("Cannot create Wayland fixture");
        managerGlobal = wl_global_create(display, &hyprland_lock_notifier_v1_interface, 1, this, bind);
        if (wl_display_add_socket(display, "omonkey-lock-test") < 0)
            throw std::runtime_error("Cannot listen on Wayland fixture socket");
        source = wl_event_loop_add_fd(wl_display_get_event_loop(display), pipe[0],
                                       WL_EVENT_READABLE, command, this);
        thread = std::thread([this] { wl_display_run(display); });
    }
    ~LockServer() {
        send('Q');
        thread.join();
        wl_display_destroy_clients(display);
        wl_event_source_remove(source);
        wl_display_destroy(display);
        ::close(pipe[0]); ::close(pipe[1]);
    }
    void send(char action) { (void)::write(pipe[1], &action, 1); }
private:
    static void destroy(wl_client *, wl_resource *resource) { wl_resource_destroy(resource); }
    static void subscribe(wl_client *client, wl_resource *manager, uint32_t id) {
        auto *self = static_cast<LockServer *>(wl_resource_get_user_data(manager));
        self->notification = wl_resource_create(client, &hyprland_lock_notification_v1_interface, 1, id);
        static const struct hyprland_lock_notification_v1_interface methods{destroy};
        wl_resource_set_implementation(self->notification, &methods, self, [](wl_resource *resource) {
            static_cast<LockServer *>(wl_resource_get_user_data(resource))->notification = nullptr;
        });
        if (self->locked) hyprland_lock_notification_v1_send_locked(self->notification);
    }
    static void bind(wl_client *client, void *data, uint32_t, uint32_t id) {
        auto *resource = wl_resource_create(client, &hyprland_lock_notifier_v1_interface, 1, id);
        static const struct hyprland_lock_notifier_v1_interface methods{destroy, subscribe};
        wl_resource_set_implementation(resource, &methods, data, nullptr);
    }
    static int command(int fd, uint32_t, void *data) {
        auto *self = static_cast<LockServer *>(data);
        char action;
        while (::read(fd, &action, 1) == 1) {
            if (action == 'Q') wl_display_terminate(self->display);
            else if (action == 'D') wl_display_destroy_clients(self->display);
            else if (action == 'R' && self->managerGlobal) {
                wl_global_destroy(self->managerGlobal);
                self->managerGlobal = nullptr;
                if (self->notification) hyprland_lock_notification_v1_send_unlocked(self->notification);
            }
            else if (action == 'L' && !self->locked) {
                self->locked = true;
                if (self->notification) hyprland_lock_notification_v1_send_locked(self->notification);
            } else if (action == 'U' && self->locked) {
                self->locked = false;
                if (self->notification) hyprland_lock_notification_v1_send_unlocked(self->notification);
            }
        }
        wl_display_flush_clients(self->display);
        return 0;
    }
    wl_display *display = nullptr;
    wl_global *managerGlobal = nullptr;
    wl_resource *notification = nullptr;
    wl_event_source *source = nullptr;
    int pipe[2]{};
    bool locked;
    std::thread thread;
};

class WaylandTestEnvironment {
public:
    explicit WaylandTestEnvironment(const QByteArray &directory)
        : runtime(qgetenv("XDG_RUNTIME_DIR")), name(qgetenv("WAYLAND_DISPLAY")) {
        qputenv("XDG_RUNTIME_DIR", directory);
        qputenv("WAYLAND_DISPLAY", "omonkey-lock-test");
    }
    ~WaylandTestEnvironment() {
        if (runtime.isNull()) qunsetenv("XDG_RUNTIME_DIR"); else qputenv("XDG_RUNTIME_DIR", runtime);
        if (name.isNull()) qunsetenv("WAYLAND_DISPLAY"); else qputenv("WAYLAND_DISPLAY", name);
    }
private:
    QByteArray runtime, name;
};
