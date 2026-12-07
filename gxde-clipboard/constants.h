// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CONSTANTS_H
#define CONSTANTS_H

#include <QGuiApplication>
#include <QIcon>
#include <QSize>
#include <QString>
#include <QStringList>

inline constexpr int WindowWidth = 328;
inline constexpr int WindowMargin = 10;
inline constexpr int WindowCornerRadius = 12;
inline constexpr int PixmapWidth = 264;
inline constexpr int PixmapHeight = 136;
inline constexpr int FileIconSize = 64;
inline constexpr int AnimationTime = 220;
inline constexpr int MaxHistoryItems = 100;

inline const QString DBusClipBoardService = QStringLiteral("org.deepin.dde.Clipboard1");
inline const QString DBusClipBoardPath = QStringLiteral("/org/deepin/dde/Clipboard1");
inline const QString DBusGxdeClipBoardService = QStringLiteral("org.gxde.Clipboard1");
inline const QString DBusGxdeClipBoardPath = QStringLiteral("/org/gxde/Clipboard1");

inline const QString TextUriListLiteral = QStringLiteral("text/uri-list");
inline const QString TextHtmlLiteral = QStringLiteral("text/html");
inline const QString TextPlainLiteral = QStringLiteral("text/plain");
inline const QString ApplicationXColorLiteral = QStringLiteral("application/x-color");
inline const QString ApplicationXQtImageLiteral = QStringLiteral("application/x-qt-image");

struct FileIconData {
    QStringList cornerIconList;
    QIcon fileIcon;
};

namespace Globals {

inline bool isWayland()
{
    if (!QGuiApplication::instance()) {
        return qEnvironmentVariable("XDG_SESSION_TYPE").contains(QStringLiteral("wayland"), Qt::CaseInsensitive);
    }
    return QGuiApplication::platformName().contains(QStringLiteral("wayland"), Qt::CaseInsensitive);
}

} // namespace Globals

#endif // CONSTANTS_H
