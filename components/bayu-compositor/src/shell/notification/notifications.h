// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef BAYU_SHELL_NOTIFICATION_NOTIFICATIONS_H_
#define BAYU_SHELL_NOTIFICATION_NOTIFICATIONS_H_

#include <memory>
#include <string>

#include "base/dbus.h"
#include "base/signal.h"
#include "shell/notification/notification_models.h"
#include "shell/notification/notification_server.h"
#include "shell/notification/notification_settings.h"

namespace bayu::shell {

class Applications;
class TaskManager;

// The notifications component without its views: the
// org.freedesktop.Notifications server, the banners on screen, the history,
// the per-application settings, and org.bayu.Notification at
// /Notification, which Settings and the session call.
class Notifications
{
public:
    struct Files {
        // shell.conf
        std::string settings;
        std::string history;
        std::string images;

        static Files defaults();
    };

    Notifications(base::dbus::Connection *bus, Applications &applications, TaskManager *tasks,
                  Files files = Files::defaults());
    ~Notifications();

    Notifications(const Notifications &) = delete;
    Notifications &operator=(const Notifications &) = delete;

    // org.freedesktop.Notifications, then org.bayu.Notification.
    bool registerServices();

    NotificationSettings &settings() { return m_settings; }
    NotificationHistory &history() { return m_history; }
    NotificationBanners &banners() { return m_banners; }
    // Invokes a history row's default action even after its banner closed.
    void invokeDefaultAction(uint32_t id) { m_server.invokeAction(id, "default"); }

private:
    base::dbus::Connection *m_bus;
    NotificationSettings m_settings;
    NotificationServer m_server;
    NotificationHistory m_history;
    NotificationBanners m_banners;
    std::unique_ptr<base::dbus::Object> m_object;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace bayu::shell

#endif // BAYU_SHELL_NOTIFICATION_NOTIFICATIONS_H_
