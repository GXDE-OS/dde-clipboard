// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ITEMDATA_H
#define ITEMDATA_H

#include <QByteArray>
#include <QDateTime>
#include <QImage>
#include <QList>
#include <QMap>
#include <QMimeData>
#include <QObject>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>

#include "constants.h"
#include "dbus/iteminfo.h"

class ItemData : public QObject
{
    Q_OBJECT
public:
    explicit ItemData(quint64 id, const QByteArray &buf, QObject *parent = nullptr);
    explicit ItemData(quint64 id, const QMimeData *mimeData, QObject *parent = nullptr);
    explicit ItemData(quint64 id, DataType type, QObject *parent = nullptr);

    static ItemData *createText(quint64 id, const QString &text, const QString &html = QString(), QObject *parent = nullptr);
    static ItemData *createImage(quint64 id, const QImage &image, const QUrl &cacheUrl = QUrl(), QObject *parent = nullptr);
    static ItemData *createFiles(quint64 id, const QList<QUrl> &urls, QObject *parent = nullptr);

    static ItemInfo decodeBuffer(const QByteArray &buf);

    quint64 id() const { return m_id; }
    DataType type() const { return m_type; }
    bool isValid() const { return m_type != Unknown; }

    QString title() const;
    QString subTitle() const;
    QString relativeTimeString(const QDateTime &now = QDateTime::currentDateTime()) const;

    const QString &text() const { return m_text; }
    QString previewText() const;
    const QString &html() const { return m_html; }
    bool isHtml() const { return m_isHtml; }
    bool isLongText() const;

    const QList<QUrl> &urls() const { return m_urls; }
    QStringList fileNames() const;
    QString fileDirectory() const;
    bool hasImageThumbnail() const;

    const QDateTime &time() const { return m_createTime; }
    void setTime(const QDateTime &time) { m_createTime = time; }

    bool dataEnabled() const { return m_enable; }
    void setDataEnabled(bool enable) { m_enable = enable; }
    bool recheckFileAvailability();

    bool isPinned() const { return m_pinned; }
    void setPinned(bool pinned) { m_pinned = pinned; }

    const QString &fingerprint() const { return m_fingerprint; }

    const QVariant &imageData() const { return m_variantImage; }
    const QImage &previewImage() const { return m_previewImage; }
    const QSize &pixSize() const { return m_pixSize; }
    const QMap<QString, QByteArray> &formatMap() const { return m_formatMap; }
    const QList<FileIconData> &iconDataList() const { return m_iconDataList; }

    QByteArray toLoaderBuffer() const;
    QMimeData *toMimeData() const;

private:
    void computeFingerprint();
    void prepareImagePreview();
    static QString extractPlainFromHtml(const QString &html);

    quint64 m_id = 0;
    QMap<QString, QByteArray> m_formatMap;
    DataType m_type = Unknown;
    QList<QUrl> m_urls;
    QVariant m_variantImage;
    QImage m_previewImage;
    QSize m_pixSize;
    QString m_text;
    QString m_html;
    bool m_isHtml = false;
    bool m_enable = true;
    bool m_pinned = false;
    QDateTime m_createTime;
    QList<FileIconData> m_iconDataList;
    QString m_fingerprint;
};

#endif // ITEMDATA_H
