// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboardimageprovider.h"

#include <QFileInfo>
#include <QIcon>
#include <QMimeDatabase>
#include <QMutexLocker>
#include <QPainter>

ClipboardImageProvider::ClipboardImageProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

void ClipboardImageProvider::registerItem(const ItemData *item)
{
    if (!item) {
        return;
    }

    QImage preview = item->previewImage();
    QList<QImage> icons;

    if (item->type() == File) {
        const auto &urls = item->urls();
        const auto &iconDataList = item->iconDataList();
        const int count = qMin(3, urls.size());
        icons.reserve(count);
        for (int i = 0; i < count; ++i) {
            const FileIconData *iconData = (i < iconDataList.size()) ? &iconDataList.at(i) : nullptr;
            icons.append(renderFileIcon(urls.at(i), iconData, QSize(FileIconSize * 2, FileIconSize * 2)));
        }
    }

    QMutexLocker locker(&m_mutex);
    if (!preview.isNull()) {
        m_previews.insert(item->id(), preview);
    }
    if (!icons.isEmpty()) {
        m_fileIcons.insert(item->id(), icons);
    }
}

void ClipboardImageProvider::unregisterItem(quint64 id)
{
    QMutexLocker locker(&m_mutex);
    m_previews.remove(id);
    m_fileIcons.remove(id);
}

void ClipboardImageProvider::clear()
{
    QMutexLocker locker(&m_mutex);
    m_previews.clear();
    m_fileIcons.clear();
}

QImage ClipboardImageProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QStringList parts = id.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return {};
    }

    bool ok = false;
    const quint64 itemId = parts.first().toULongLong(&ok);
    if (!ok) {
        return {};
    }

    QImage result;
    {
        QMutexLocker locker(&m_mutex);
        if (parts.size() >= 3 && parts.at(1) == QLatin1String("file")) {
            const int fileIdx = parts.at(2).toInt(&ok);
            if (ok && m_fileIcons.contains(itemId)) {
                const auto &list = m_fileIcons.value(itemId);
                if (fileIdx >= 0 && fileIdx < list.size()) {
                    result = list.at(fileIdx);
                }
            }
        } else if (m_previews.contains(itemId)) {
            result = m_previews.value(itemId);
        }
    }

    if (result.isNull()) {
        return {};
    }

    if (size) {
        *size = result.size();
    }

    if (requestedSize.isValid() && requestedSize.width() > 0 && requestedSize.height() > 0) {
        result = result.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return result;
}

QImage ClipboardImageProvider::renderFileIcon(const QUrl &url, const FileIconData *iconData, const QSize &targetSize)
{
    QIcon icon;
    QStringList emblems;

    if (iconData && !iconData->fileIcon.isNull()) {
        icon = iconData->fileIcon;
        emblems = iconData->cornerIconList;
    } else {
        const QString localPath = url.isLocalFile() ? url.toLocalFile() : url.path();
        const QFileInfo info(localPath);
        QMimeDatabase db;

        if (info.exists() && info.isDir()) {
            icon = QIcon::fromTheme(QStringLiteral("folder"),
                                    QIcon::fromTheme(QStringLiteral("inode-directory")));
        } else {
            const QMimeType mime = db.mimeTypeForFile(localPath);
            icon = QIcon::fromTheme(mime.iconName(),
                                    QIcon::fromTheme(mime.genericIconName(),
                                                     QIcon::fromTheme(QStringLiteral("text-x-generic"))));
        }

        if (info.exists()) {
            if (info.isSymLink()) {
                emblems.append(QStringLiteral("emblem-symbolic-link"));
            }
            if (!info.isWritable()) {
                emblems.append(QStringLiteral("emblem-readonly"));
            }
            if (!info.isReadable()) {
                emblems.append(QStringLiteral("emblem-unreadable"));
            }
        }
    }

    QImage canvas(targetSize, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    QPainter painter(&canvas);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);

    if (!icon.isNull()) {
        const QPixmap pix = icon.pixmap(targetSize);
        if (!pix.isNull()) {
            const QSize scaled = pix.size().scaled(targetSize, Qt::KeepAspectRatio);
            const QRect drawRect((targetSize.width() - scaled.width()) / 2,
                                 (targetSize.height() - scaled.height()) / 2,
                                 scaled.width(),
                                 scaled.height());
            painter.drawPixmap(drawRect, pix);
        }
    } else {
        // Minimal clean fallback document glyph if the system has no icon theme installed
        const int pad = targetSize.width() / 6;
        QRect docRect(pad, pad / 2, targetSize.width() - 2 * pad, targetSize.height() - pad);
        painter.setPen(QPen(QColor(130, 145, 165, 180), 2));
        painter.setBrush(QColor(235, 240, 248, 220));
        painter.drawRoundedRect(docRect, 10, 10);
        painter.setPen(QPen(QColor(110, 130, 155, 180), 3, Qt::SolidLine, Qt::RoundCap));
        const int lx = docRect.left() + docRect.width() / 5;
        const int rx = docRect.right() - docRect.width() / 5;
        for (int i = 0; i < 3; ++i) {
            const int y = docRect.top() + docRect.height() * (i + 2) / 6;
            painter.drawLine(lx, y, (i == 2) ? (lx + (rx - lx) * 2 / 3) : rx, y);
        }
    }

    if (!emblems.isEmpty()) {
        const int emblemDim = targetSize.width() / 4;
        const int margin = targetSize.width() / 12;
        for (int i = 0; i < qMin(2, emblems.size()); ++i) {
            const QIcon emblemIcon = QIcon::fromTheme(emblems.at(i));
            if (emblemIcon.isNull()) {
                continue;
            }
            const int x = (i == 0) ? (targetSize.width() - emblemDim - margin) : margin;
            const int y = targetSize.height() - emblemDim - margin;
            painter.drawPixmap(QRect(x, y, emblemDim, emblemDim), emblemIcon.pixmap(emblemDim, emblemDim));
        }
    }

    return canvas;
}
