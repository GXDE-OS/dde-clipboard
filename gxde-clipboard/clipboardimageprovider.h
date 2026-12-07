// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLIPBOARDIMAGEPROVIDER_H
#define CLIPBOARDIMAGEPROVIDER_H

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>
#include <QUrl>

#include "itemdata.h"

class ClipboardImageProvider : public QQuickImageProvider
{
public:
    ClipboardImageProvider();

    void registerItem(const ItemData *item);
    void unregisterItem(quint64 id);
    void clear();

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    static QImage renderFileIcon(const QUrl &url, const FileIconData *iconData, const QSize &targetSize);

    mutable QMutex m_mutex;
    QHash<quint64, QImage> m_previews;
    QHash<quint64, QList<QImage>> m_fileIcons;
};

#endif // CLIPBOARDIMAGEPROVIDER_H
