// Copyright (C) 2019 ~ 2022 Uniontech Technology Co., Ltd.
// SPDX-FileCopyrightText: 2018 - 2023 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <QGuiApplication>
#include <QDBusError>
#include <QDBusConnection>

#include <csignal>

#include "clipboarddaemon.h"

int main(int argc, char *argv[])
{
    // Ignore SIGPIPE when Wayland/X11 clipboard consumers close paste pipes early
    std::signal(SIGPIPE, SIG_IGN);

    QGuiApplication a(argc, argv);
    a.setOrganizationName("gxde");
    a.setApplicationName("gxde-clipboard-daemon");

    const QString interface = "org.deepin.dde.daemon.Clipboard1";
    const QString path = "/org/deepin/dde/daemon/Clipboard1";
    if (!QDBusConnection::sessionBus().registerService(interface)) {
        qWarning() << "DBus register failed, error message:" << QDBusConnection::sessionBus().lastError().message();
        return -1;
    }

    ClipboardDaemon daemon;
    QDBusConnection::sessionBus().registerObject(path, &daemon, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
    qDebug() << "gxde-clipboard-daemon started";

    return a.exec();
}