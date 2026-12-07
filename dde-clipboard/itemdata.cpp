// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "itemdata.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMimeDatabase>
#include <QPixmap>
#include <QTextDocumentFragment>

namespace {

constexpr int MaxDirectTextBytes = 10 * 1024 * 1024;
constexpr int LongTextCharThreshold = 140;
constexpr int LongTextLineThreshold = 4;

QImage variantToImage(const QVariant &value)
{
    if (!value.isValid() || value.isNull()) {
        return {};
    }
    if (value.canConvert<QImage>()) {
        QImage img = qvariant_cast<QImage>(value);
        if (!img.isNull()) {
            return img;
        }
    }
    if (value.canConvert<QPixmap>()) {
        QPixmap pix = qvariant_cast<QPixmap>(value);
        if (!pix.isNull()) {
            return pix.toImage();
        }
    }
    return {};
}

} // namespace

ItemInfo ItemData::decodeBuffer(const QByteArray &buf)
{
    QByteArray tempBuf = buf;
    ItemInfo info;
    info.m_enable = true;

    QDataStream stream(&tempBuf, QIODevice::ReadOnly);
    stream.setVersion(QDataStream::Qt_5_11);
    int type = Unknown;
    QByteArray iconBuf;

    stream >> info.m_formatMap
           >> type
           >> info.m_urls
           >> info.m_hasImage;
    if (info.m_hasImage) {
        stream >> info.m_variantImage;
        stream >> info.m_pixSize;
    }

    stream >> info.m_enable
           >> info.m_text
           >> info.m_createTime
           >> iconBuf;

    if (!iconBuf.isEmpty()) {
        QDataStream stream2(&iconBuf, QIODevice::ReadOnly);
        stream2.setVersion(QDataStream::Qt_5_11);
        for (int i = 0; i < info.m_urls.size() && !stream2.atEnd(); ++i) {
            FileIconData data;
            stream2 >> data.cornerIconList >> data.fileIcon;
            if (!data.fileIcon.isNull()) {
                info.m_iconDataList.push_back(data);
            }
        }
    }

    info.m_type = static_cast<DataType>(type);
    return info;
}

ItemData::ItemData(quint64 id, const QByteArray &buf, QObject *parent)
    : QObject(parent)
    , m_id(id)
{
    const ItemInfo info = decodeBuffer(buf);
    const QStringList formats = info.m_formatMap.keys();

    if (formats.contains(ApplicationXQtImageLiteral) || info.m_type == Image) {
        m_variantImage = info.m_variantImage;
        QImage img = variantToImage(m_variantImage);
        if (img.isNull()) {
            return;
        }
        m_urls = info.m_urls;
        m_pixSize = info.m_pixSize.isValid() ? info.m_pixSize : img.size();
        m_type = Image;
    } else if (formats.contains(TextUriListLiteral) || info.m_type == File) {
        m_urls = info.m_urls;
        if (m_urls.isEmpty()) {
            return;
        }
        m_type = File;
    } else if (formats.contains(TextPlainLiteral) || formats.contains(TextHtmlLiteral) || info.m_type == Text) {
        if (formats.contains(TextHtmlLiteral)) {
            m_html = QString::fromUtf8(info.m_formatMap.value(TextHtmlLiteral));
            m_isHtml = !m_html.trimmed().isEmpty();
        }
        m_text = info.m_text;
        if (m_text.isEmpty() && formats.contains(TextPlainLiteral)) {
            m_text = QString::fromUtf8(info.m_formatMap.value(TextPlainLiteral));
        }
        if (m_text.isEmpty() && m_isHtml) {
            m_text = extractPlainFromHtml(m_html);
        }
        if (m_text.isEmpty()) {
            return;
        }
        m_type = Text;
    } else {
        return;
    }

    m_createTime = info.m_createTime.isValid() ? info.m_createTime : QDateTime::currentDateTime();
    m_enable = info.m_enable;
    m_iconDataList = info.m_iconDataList;
    m_formatMap = info.m_formatMap;

    prepareImagePreview();
    computeFingerprint();
}

ItemData::ItemData(quint64 id, const QMimeData *mimeData, QObject *parent)
    : QObject(parent)
    , m_id(id)
{
    if (!mimeData || mimeData->formats().isEmpty()) {
        return;
    }

    if (mimeData->hasImage()) {
        QImage img = variantToImage(mimeData->imageData());
        if (img.isNull()) {
            return;
        }
        m_variantImage = img;
        m_pixSize = img.size();
        m_formatMap.insert(ApplicationXQtImageLiteral, QByteArray());
        m_type = Image;
    } else if (mimeData->hasUrls()) {
        m_urls = mimeData->urls();
        if (m_urls.isEmpty()) {
            return;
        }
        for (const QString &format : mimeData->formats()) {
            const QByteArray payload = mimeData->data(format);
            if (!payload.isEmpty()) {
                m_formatMap.insert(format, payload);
            }
        }
        if (!m_formatMap.contains(TextUriListLiteral)) {
            QByteArray encodedUrls;
            for (const QUrl &url : m_urls) {
                encodedUrls.append(url.toEncoded());
                encodedUrls.append("\r\n");
            }
            m_formatMap.insert(TextUriListLiteral, encodedUrls);
        }
        m_type = File;
    } else if (mimeData->hasText() || mimeData->hasHtml()) {
        if (mimeData->hasHtml()) {
            m_html = mimeData->html();
            m_isHtml = !m_html.trimmed().isEmpty();
            if (m_isHtml) {
                m_formatMap.insert(TextHtmlLiteral, m_html.toUtf8());
            }
        }
        m_text = mimeData->hasText() ? mimeData->text() : extractPlainFromHtml(m_html);
        const QByteArray utf8 = m_text.toUtf8();
        if (m_text.isEmpty() || utf8.size() > MaxDirectTextBytes) {
            return;
        }
        m_formatMap.insert(TextPlainLiteral, utf8);
        m_type = Text;
    } else {
        return;
    }

    m_createTime = QDateTime::currentDateTime();
    m_enable = true;

    prepareImagePreview();
    computeFingerprint();
}

ItemData::ItemData(quint64 id, DataType type, QObject *parent)
    : QObject(parent)
    , m_id(id)
    , m_type(type)
    , m_createTime(QDateTime::currentDateTime())
{
}

ItemData *ItemData::createText(quint64 id, const QString &text, const QString &html, QObject *parent)
{
    if (text.isEmpty() && html.isEmpty()) {
        return nullptr;
    }
    auto *item = new ItemData(id, Text, parent);
    item->m_html = html;
    item->m_isHtml = !html.trimmed().isEmpty();
    item->m_text = !text.isEmpty() ? text : extractPlainFromHtml(html);
    item->m_formatMap.insert(TextPlainLiteral, item->m_text.toUtf8());
    if (item->m_isHtml) {
        item->m_formatMap.insert(TextHtmlLiteral, html.toUtf8());
    }
    item->computeFingerprint();
    return item;
}

ItemData *ItemData::createImage(quint64 id, const QImage &image, const QUrl &cacheUrl, QObject *parent)
{
    if (image.isNull()) {
        return nullptr;
    }
    auto *item = new ItemData(id, Image, parent);
    item->m_variantImage = image;
    item->m_pixSize = image.size();
    item->m_formatMap.insert(ApplicationXQtImageLiteral, QByteArray());
    if (cacheUrl.isValid()) {
        item->m_urls.append(cacheUrl);
        item->m_formatMap.insert(TextUriListLiteral, cacheUrl.toEncoded());
    }
    item->prepareImagePreview();
    item->computeFingerprint();
    return item;
}

ItemData *ItemData::createFiles(quint64 id, const QList<QUrl> &urls, QObject *parent)
{
    if (urls.isEmpty()) {
        return nullptr;
    }
    auto *item = new ItemData(id, File, parent);
    item->m_urls = urls;
    QByteArray encodedUrls;
    for (const QUrl &url : urls) {
        encodedUrls.append(url.toEncoded());
        encodedUrls.append("\r\n");
    }
    item->m_formatMap.insert(TextUriListLiteral, encodedUrls);
    item->prepareImagePreview();
    item->computeFingerprint();
    return item;
}

QString ItemData::title() const
{
    switch (m_type) {
    case Image:
        return QCoreApplication::translate("ItemData", "Picture");
    case Text:
        return QCoreApplication::translate("ItemData", "Text");
    case File:
        return QCoreApplication::translate("ItemData", "File");
    default:
        return {};
    }
}

QString ItemData::subTitle() const
{
    switch (m_type) {
    case Image:
        if (m_pixSize.isValid()) {
            return QStringLiteral("%1 × %2 px").arg(m_pixSize.width()).arg(m_pixSize.height());
        }
        return {};
    case Text:
        return QCoreApplication::translate("ItemData", "%1 characters").arg(m_text.length());
    case File: {
        QString base;
        if (m_urls.size() == 1) {
            const QUrl &url = m_urls.first();
            base = url.isLocalFile() ? QFileInfo(url.toLocalFile()).fileName() : url.fileName();
            if (base.isEmpty()) {
                base = url.toDisplayString();
            }
        } else if (m_urls.size() > 1) {
            const QUrl &firstUrl = m_urls.first();
            const QString firstName = firstUrl.isLocalFile()
                ? QFileInfo(firstUrl.toLocalFile()).fileName()
                : firstUrl.fileName();
            base = QCoreApplication::translate("ItemWidget", "%1 files (%2...)")
                       .arg(m_urls.size())
                       .arg(firstName);
        }
        if (!m_enable) {
            base += QStringLiteral(" ") + QCoreApplication::translate("ItemWidget", "(File deleted)");
        }
        return base;
    }
    default:
        return {};
    }
}

QString ItemData::relativeTimeString(const QDateTime &now) const
{
    if (!m_createTime.isValid()) {
        return {};
    }
    const qint64 days = m_createTime.daysTo(now);
    const qint64 secs = m_createTime.secsTo(now);

    if (days >= 7) {
        return m_createTime.toString(QStringLiteral("yyyy/MM/dd"));
    }
    if (days >= 2) {
        return m_createTime.toString(QStringLiteral("ddd hh:mm"));
    }
    if (days >= 1) {
        return QCoreApplication::translate("ItemWidget", "Yesterday")
            + m_createTime.toString(QStringLiteral(" hh:mm"));
    }
    if (secs < 60) {
        return QCoreApplication::translate("ItemWidget", "Just now");
    }
    if (secs < 2 * 60) {
        return QCoreApplication::translate("ItemWidget", "1 minute ago");
    }
    if (secs < 60 * 60) {
        return QCoreApplication::translate("ItemWidget", "%1 minutes ago").arg(secs / 60);
    }
    if (secs < 2 * 60 * 60) {
        return QCoreApplication::translate("ItemWidget", "1 hour ago");
    }
    return QCoreApplication::translate("ItemWidget", "%1 hours ago").arg(secs / 3600);
}

QString ItemData::previewText() const
{
    return m_text;
}

bool ItemData::isLongText() const
{
    if (m_type != Text) {
        return false;
    }
    if (m_text.length() > LongTextCharThreshold) {
        return true;
    }
    return m_text.count(QLatin1Char('\n')) >= LongTextLineThreshold;
}

QStringList ItemData::fileNames() const
{
    QStringList names;
    names.reserve(m_urls.size());
    for (const QUrl &url : m_urls) {
        const QString name = url.isLocalFile() ? QFileInfo(url.toLocalFile()).fileName() : url.fileName();
        names.append(name.isEmpty() ? url.toDisplayString() : name);
    }
    return names;
}

QString ItemData::fileDirectory() const
{
    if (m_urls.isEmpty()) {
        return {};
    }
    const QUrl &first = m_urls.first();
    if (!first.isLocalFile()) {
        return first.toDisplayString(QUrl::RemoveFilename);
    }
    QString dirPath = QFileInfo(first.toLocalFile()).absolutePath();
    const QString home = QDir::homePath();
    if (!home.isEmpty() && dirPath.startsWith(home)) {
        dirPath.replace(0, home.length(), QStringLiteral("~"));
    }
    return dirPath;
}

bool ItemData::hasImageThumbnail() const
{
    return !m_previewImage.isNull();
}

bool ItemData::recheckFileAvailability()
{
    if (m_type != File) {
        return m_enable;
    }
    bool anyExists = false;
    for (const QUrl &url : m_urls) {
        if (!url.isLocalFile() || QFileInfo::exists(url.toLocalFile())) {
            anyExists = true;
            break;
        }
    }
    m_enable = anyExists;
    return m_enable;
}

QByteArray ItemData::toLoaderBuffer() const
{
    QByteArray buf;
    QDataStream stream(&buf, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_5_11);
    QByteArray iconBuf;

    const bool hasImage = (m_type == Image && m_variantImage.isValid());
    stream << m_formatMap
           << static_cast<int>(m_type)
           << m_urls
           << hasImage;
    if (hasImage) {
        stream << m_variantImage;
        stream << m_pixSize;
    }
    stream << m_enable
           << m_text
           << m_createTime
           << iconBuf;
    return buf;
}

QMimeData *ItemData::toMimeData() const
{
    auto *mime = new QMimeData();
    for (auto it = m_formatMap.cbegin(); it != m_formatMap.cend(); ++it) {
        if (it.key() == ApplicationXQtImageLiteral) {
            continue;
        }
        mime->setData(it.key(), it.value());
    }

    if (m_type == Image) {
        QImage fullImage;
        if (m_urls.size() == 1 && m_urls.first().isLocalFile()) {
            QImageReader reader(m_urls.first().toLocalFile());
            reader.setAutoTransform(true);
            fullImage = reader.read();
        }
        if (fullImage.isNull()) {
            fullImage = variantToImage(m_variantImage);
        }
        if (fullImage.isNull()) {
            fullImage = m_previewImage;
        }
        if (!fullImage.isNull()) {
            mime->setImageData(fullImage);
        }
    } else if (m_type == File) {
        mime->setUrls(m_urls);
    } else if (m_type == Text) {
        mime->setText(m_text);
        if (m_isHtml) {
            mime->setHtml(m_html);
        }
    }
    return mime;
}

void ItemData::prepareImagePreview()
{
    if (m_type == Image) {
        QImage img = variantToImage(m_variantImage);
        if (img.isNull() && m_urls.size() == 1 && m_urls.first().isLocalFile()) {
            QImageReader reader(m_urls.first().toLocalFile());
            reader.setAutoTransform(true);
            img = reader.read();
        }
        if (!img.isNull()) {
            if (!m_pixSize.isValid()) {
                m_pixSize = img.size();
            }
            const QSize maxPreview(PixmapWidth * 2, PixmapHeight * 2);
            if (img.width() > maxPreview.width() || img.height() > maxPreview.height()) {
                m_previewImage = img.scaled(maxPreview, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            } else {
                m_previewImage = img;
            }
        }
    } else if (m_type == File && m_urls.size() == 1) {
        const QUrl &url = m_urls.first();
        if (url.isLocalFile()) {
            const QString localPath = url.toLocalFile();
            QMimeDatabase db;
            const QMimeType mime = db.mimeTypeForFile(localPath);
            if (mime.name().startsWith(QStringLiteral("image/")) && QFileInfo::exists(localPath)) {
                QImageReader reader(localPath);
                reader.setAutoTransform(true);
                const QSize origSize = reader.size();
                const QSize maxPreview(PixmapWidth * 2, PixmapHeight * 2);
                if (origSize.isValid()
                    && (origSize.width() > maxPreview.width() || origSize.height() > maxPreview.height())) {
                    reader.setScaledSize(origSize.scaled(maxPreview, Qt::KeepAspectRatio));
                }
                QImage thumb = reader.read();
                if (!thumb.isNull()) {
                    m_previewImage = thumb;
                }
            }
        }
    }
}

void ItemData::computeFingerprint()
{
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArray::number(static_cast<int>(m_type)));
    hash.addData(":");

    if (m_type == Text) {
        hash.addData(m_text.toUtf8());
        if (m_isHtml) {
            hash.addData("|html|");
            hash.addData(m_html.toUtf8());
        }
    } else if (m_type == File) {
        for (const QUrl &url : m_urls) {
            hash.addData(url.toEncoded());
            hash.addData("\n");
        }
    } else if (m_type == Image) {
        hash.addData(QByteArray::number(m_pixSize.width()));
        hash.addData("x");
        hash.addData(QByteArray::number(m_pixSize.height()));
        if (!m_previewImage.isNull()) {
            QImage small = m_previewImage.scaled(64, 64, Qt::KeepAspectRatio, Qt::FastTransformation)
                               .convertToFormat(QImage::Format_RGBA8888);
            hash.addData(QByteArrayView(small.constBits(), small.sizeInBytes()));
        }
    }

    m_fingerprint = QString::fromLatin1(hash.result().toHex());
}

QString ItemData::extractPlainFromHtml(const QString &html)
{
    return QTextDocumentFragment::fromHtml(html).toPlainText().trimmed();
}
