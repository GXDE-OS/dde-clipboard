// SPDX-FileCopyrightText: 2011 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "waylandcopyclient.h"
#include "datacontroldevice.h"
#include "datacontroldevicemanager.h"
#include "datacontroloffer.h"
#include "datacontrolsource.h"
#include "readpipedatatask.h"

#include <QAbstractEventDispatcher>
#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QDebug>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QPixmap>
#include <QThreadPool>
#include <QUrl>

#include <cerrno>
#include <unistd.h>
#include <wayland-client.h>

#include "data-control-client-protocol.h"

namespace {

const QString ApplicationXQtImageLiteral = QStringLiteral("application/x-qt-image");
const QString TextPlainUtf8Literal = QStringLiteral("text/plain;charset=utf-8");
const QString TextPlainLiteral = QStringLiteral("text/plain");
const QString Utf8StringLiteral = QStringLiteral("UTF8_STRING");
const QString TextHtmlLiteral = QStringLiteral("text/html");
const QString TextUriListLiteral = QStringLiteral("text/uri-list");
const QString GnomeCopiedFilesLiteral = QStringLiteral("x-special/gnome-copied-files");
const QString DfmFileIconsLiteral = QStringLiteral("x-dfm-copied/file-icons");
const QString InternalMarkerMime = QStringLiteral("application/x-gxde-clipboard-internal");
const QString LegacyInternalMarkerMime = QStringLiteral("FROM_DEEPIN_CLIPBOARD_MANAGER");

QStringList imageReadMimeFormats()
{
    QStringList formats;
    const auto supported = QImageReader::supportedImageFormats();
    formats.reserve(supported.size());
    for (const QByteArray &fmt : supported) {
        formats.append(QStringLiteral("image/") + QString::fromLatin1(fmt.toLower()));
    }
    const int pngIndex = formats.indexOf(QStringLiteral("image/png"));
    if (pngIndex > 0) {
        formats.move(pngIndex, 0);
    }
    return formats;
}

void writeAllAndClose(int fd, const QByteArray &data)
{
    if (fd < 0) {
        return;
    }
    const char *ptr = data.constData();
    qsizetype remaining = data.size();
    while (remaining > 0) {
        const ssize_t written = ::write(fd, ptr, static_cast<size_t>(remaining));
        if (written > 0) {
            ptr += written;
            remaining -= written;
        } else if (written < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    ::close(fd);
}

QByteArray getByteArray(const QMimeData *mimeData, const QString &mimeType)
{
    if (!mimeData) {
        return {};
    }

    if (mimeType == InternalMarkerMime) {
        return QByteArrayLiteral("1");
    }

    if (mimeType == TextPlainUtf8Literal || mimeType == TextPlainLiteral || mimeType == Utf8StringLiteral) {
        if (mimeData->hasText()) {
            return mimeData->text().toUtf8();
        }
        if (mimeData->hasUrls()) {
            QStringList paths;
            for (const QUrl &u : mimeData->urls()) {
                paths.append(u.isLocalFile() ? u.toLocalFile() : u.toString());
            }
            return paths.join(QLatin1Char('\n')).toUtf8();
        }
        return mimeData->data(TextPlainLiteral);
    }

    if (mimeType == TextHtmlLiteral) {
        if (mimeData->hasHtml()) {
            return mimeData->html().toUtf8();
        }
        return mimeData->data(TextHtmlLiteral);
    }

    if (mimeData->hasImage()
        && (mimeType == ApplicationXQtImageLiteral || mimeType.startsWith(QStringLiteral("image/")))) {
        QImage image = qvariant_cast<QImage>(mimeData->imageData());
        if (image.isNull() && mimeData->imageData().canConvert<QPixmap>()) {
            image = qvariant_cast<QPixmap>(mimeData->imageData()).toImage();
        }
        if (!image.isNull()) {
            QBuffer buf;
            buf.open(QIODevice::WriteOnly);
            QByteArray fmt = "PNG";
            if (mimeType.startsWith(QStringLiteral("image/"))) {
                const QByteArray requested = mimeType.mid(6).toUpper().toLatin1();
                if (QImageWriter::supportedImageFormats().contains(requested)) {
                    fmt = requested;
                }
            }
            QImageWriter wr(&buf, fmt);
            wr.write(image);
            return buf.buffer();
        }
    }

    if (mimeType == QStringLiteral("application/x-color") && mimeData->hasColor()) {
        return qvariant_cast<QColor>(mimeData->colorData()).name().toLatin1();
    }

    if (mimeType == TextUriListLiteral && mimeData->hasUrls()) {
        QByteArray content;
        for (const QUrl &u : mimeData->urls()) {
            content.append(u.toEncoded());
            content.append("\r\n");
        }
        return content;
    }

    if (mimeType == GnomeCopiedFilesLiteral) {
        const QByteArray existing = mimeData->data(GnomeCopiedFilesLiteral);
        if (!existing.isEmpty()) {
            return existing;
        }
        if (mimeData->hasUrls()) {
            QByteArray content("copy\n");
            const QList<QUrl> urls = mimeData->urls();
            for (int i = 0; i < urls.size(); ++i) {
                content.append(urls.at(i).toEncoded());
                if (i + 1 < urls.size()) {
                    content.append('\n');
                }
            }
            return content;
        }
    }

    return mimeData->data(mimeType);
}

} // namespace

DMimeData::DMimeData() = default;
DMimeData::~DMimeData() = default;

QVariant DMimeData::retrieveData(const QString &mimeType, QMetaType preferredType) const
{
    QVariant data = QMimeData::retrieveData(mimeType, preferredType);
    if (mimeType == ApplicationXQtImageLiteral) {
        if (data.isNull() || (data.userType() == QMetaType::QByteArray && data.toByteArray().isEmpty())) {
            const QStringList imageFormats = imageReadMimeFormats();
            for (const QString &fmt : imageFormats) {
                data = QMimeData::retrieveData(fmt, preferredType);
                if (!data.isNull() && !(data.userType() == QMetaType::QByteArray && data.toByteArray().isEmpty())) {
                    break;
                }
            }
        }
        const int typeId = preferredType.id();
        if (data.userType() == QMetaType::QByteArray
            && (typeId == QMetaType::QImage || typeId == QMetaType::QPixmap || typeId == QMetaType::QBitmap)) {
            data = QImage::fromData(data.toByteArray());
        }
    } else if (mimeType == TextPlainLiteral
               && (data.isNull() || (data.userType() == QMetaType::QByteArray && data.toByteArray().isEmpty()))) {
        QVariant utf8 = QMimeData::retrieveData(TextPlainUtf8Literal, preferredType);
        if (!utf8.isNull()) {
            data = utf8;
        } else {
            QVariant u8s = QMimeData::retrieveData(Utf8StringLiteral, preferredType);
            if (!u8s.isNull()) {
                data = u8s;
            }
        }
    } else if (mimeType == QStringLiteral("application/x-color") && data.userType() == QMetaType::QByteArray) {
        const QByteArray ba = data.toByteArray();
        if (ba.size() == 8) {
            const auto *colBuf = reinterpret_cast<const ushort *>(ba.constData());
            QColor c;
            c.setRgbF(qreal(colBuf[0]) / qreal(0xFFFF),
                      qreal(colBuf[1]) / qreal(0xFFFF),
                      qreal(colBuf[2]) / qreal(0xFFFF),
                      qreal(colBuf[3]) / qreal(0xFFFF));
            data = c;
        }
    }
    return data;
}

WaylandCopyClient::WaylandCopyClient(QObject *parent)
    : QObject(parent)
    , m_mimeData(new DMimeData())
{
}

WaylandCopyClient::~WaylandCopyClient()
{
    Q_EMIT dataOfferedNew();
    cleanupDisplay();
    if (m_mimeData) {
        delete m_mimeData;
    }
    if (m_pendingMimeData) {
        delete m_pendingMimeData;
    }
}

void WaylandCopyClient::cleanupDisplay()
{
    if (m_socketNotifier) {
        m_socketNotifier->setEnabled(false);
        delete m_socketNotifier;
        m_socketNotifier = nullptr;
    }
    if (m_currentOffer) {
        delete m_currentOffer;
        m_currentOffer = nullptr;
    }
    if (m_copyControlSource) {
        m_copyControlSource->destroy();
        delete m_copyControlSource;
        m_copyControlSource = nullptr;
    }
    if (m_dataControlDevice) {
        m_dataControlDevice->destroy();
        delete m_dataControlDevice;
        m_dataControlDevice = nullptr;
    }
    if (m_dataControlDeviceManager) {
        m_dataControlDeviceManager->release();
        delete m_dataControlDeviceManager;
        m_dataControlDeviceManager = nullptr;
    }
    if (m_seat) {
        wl_seat_destroy(m_seat);
        m_seat = nullptr;
    }
    if (m_registry) {
        wl_registry_destroy(m_registry);
        m_registry = nullptr;
    }
    if (m_display) {
        wl_display_disconnect(m_display);
        m_display = nullptr;
    }
}

bool WaylandCopyClient::init(const QString &socketName)
{
    cleanupDisplay();

    const QByteArray sockUtf8 = socketName.toUtf8();
    m_display = wl_display_connect(socketName.isEmpty() ? nullptr : sockUtf8.constData());
    if (!m_display) {
        qWarning() << "WaylandCopyClient: failed to connect to Wayland display"
                   << (socketName.isEmpty() ? qEnvironmentVariable("WAYLAND_DISPLAY") : socketName);
        return false;
    }
    qInfo() << "WaylandCopyClient: Connection established";

    m_registry = wl_display_get_registry(m_display);
    if (!m_registry) {
        qWarning() << "WaylandCopyClient: wl_display_get_registry failed";
        cleanupDisplay();
        return false;
    }

    static const wl_registry_listener s_registryListener = {
        .global = [](void *data, wl_registry *reg, uint32_t name, const char *interface, uint32_t version) {
            auto *self = static_cast<WaylandCopyClient *>(data);
            if (!self || !interface) {
                return;
            }
            if (qstrcmp(interface, "wl_seat") == 0 && !self->m_seat) {
                self->m_seat = static_cast<wl_seat *>(
                    wl_registry_bind(reg, name, &wl_seat_interface, qMin(version, 7u)));
                qInfo() << "WaylandCopyClient: wl_seat found";
            } else if (qstrcmp(interface, "zwlr_data_control_manager_v1") == 0 && !self->m_dataControlDeviceManager) {
                auto *manager = static_cast<zwlr_data_control_manager_v1 *>(
                    wl_registry_bind(reg, name, &zwlr_data_control_manager_v1_interface, qMin(version, 2u)));
                self->m_dataControlDeviceManager = new DataControlDeviceManager(self);
                self->m_dataControlDeviceManager->setup(manager);
                qInfo() << "WaylandCopyClient: DataControlManager found";
            }
        },
        .global_remove = [](void *, wl_registry *, uint32_t) {}
    };

    wl_registry_add_listener(m_registry, &s_registryListener, this);
    if (wl_display_roundtrip(m_display) < 0) {
        qWarning() << "WaylandCopyClient: initial wl_display_roundtrip failed";
        cleanupDisplay();
        return false;
    }

    if (m_dataControlDeviceManager && m_seat) {
        m_dataControlDevice = m_dataControlDeviceManager->getDataDevice(m_seat, this);
        if (m_dataControlDevice) {
            connectDevice(m_dataControlDevice);
            wl_display_roundtrip(m_display);
            qInfo() << "WaylandCopyClient: Initialization complete";
        }
    }

    if (!m_dataControlDevice) {
        qWarning() << "WaylandCopyClient: Failed to create DataControlDevice (missing seat or wlr-data-control)";
        cleanupDisplay();
        return false;
    }

    const int displayFd = wl_display_get_fd(m_display);
    m_socketNotifier = new QSocketNotifier(displayFd, QSocketNotifier::Read, this);
    connect(m_socketNotifier, &QSocketNotifier::activated, this, &WaylandCopyClient::dispatchWaylandEvents);

    if (auto *dispatcher = QAbstractEventDispatcher::instance()) {
        connect(dispatcher, &QAbstractEventDispatcher::aboutToBlock,
                this, &WaylandCopyClient::flushWaylandEvents, Qt::UniqueConnection);
    }

    wl_display_flush(m_display);
    return true;
}

void WaylandCopyClient::dispatchWaylandEvents()
{
    if (!m_display) {
        return;
    }

    while (wl_display_prepare_read(m_display) != 0) {
        if (wl_display_dispatch_pending(m_display) < 0) {
            break;
        }
    }
    wl_display_flush(m_display);

    if (wl_display_read_events(m_display) < 0) {
        if (wl_display_get_error(m_display) != 0) {
            qWarning() << "WaylandCopyClient: display connection lost, error:" << wl_display_get_error(m_display);
            cleanupDisplay();
        }
        return;
    }

    if (wl_display_dispatch_pending(m_display) < 0 || wl_display_get_error(m_display) != 0) {
        qWarning() << "WaylandCopyClient: dispatch error:" << wl_display_get_error(m_display);
        cleanupDisplay();
        return;
    }
    wl_display_flush(m_display);
}

void WaylandCopyClient::flushWaylandEvents()
{
    if (!m_display) {
        return;
    }
    if (wl_display_dispatch_pending(m_display) < 0 || wl_display_get_error(m_display) != 0) {
        qWarning() << "WaylandCopyClient: Wayland protocol error:" << wl_display_get_error(m_display);
        cleanupDisplay();
        return;
    }
    wl_display_flush(m_display);
}

void WaylandCopyClient::connectDevice(DataControlDeviceV1 *device)
{
    connect(device, &DataControlDeviceV1::selectionCleared, this, [this]() {
        if (m_currentOffer) {
            m_currentOffer->deleteLater();
            m_currentOffer = nullptr;
        }
    });

    connect(device, &DataControlDeviceV1::dataOffered, this, &WaylandCopyClient::onDataOffered);

    connect(device, &DataControlDeviceV1::finished, this, [this]() {
        qWarning() << "WaylandCopyClient: DataControlDevice finished by compositor";
        m_dataControlDevice = nullptr;
    });
}

QStringList WaylandCopyClient::selectMimeTypesToRead(const QStringList &offered)
{
    QStringList selected;
    if (offered.isEmpty()) {
        return selected;
    }

    // Never read back our own published clipboard source or internal transfer markers
    if (offered.contains(InternalMarkerMime) || offered.contains(LegacyInternalMarkerMime)) {
        return selected;
    }

    // 1. File / URI copies
    if (offered.contains(TextUriListLiteral)) {
        selected.append(TextUriListLiteral);
        if (offered.contains(GnomeCopiedFilesLiteral)) {
            selected.append(GnomeCopiedFilesLiteral);
        }
        if (offered.contains(DfmFileIconsLiteral)) {
            selected.append(DfmFileIconsLiteral);
        }
        return selected;
    }

    // 2. Pure image copies: choose a single preferred format to avoid reading 10+ redundant copies
    const QStringList preferredImages = {
        QStringLiteral("image/png"),
        QStringLiteral("image/webp"),
        QStringLiteral("image/jpeg"),
        QStringLiteral("image/bmp"),
        QStringLiteral("image/gif"),
    };
    for (const QString &imgMime : preferredImages) {
        if (offered.contains(imgMime)) {
            selected.append(imgMime);
            return selected;
        }
    }
    for (const QString &mime : offered) {
        if (mime.startsWith(QStringLiteral("image/")) && !mime.contains(QStringLiteral("svg"))) {
            selected.append(mime);
            return selected;
        }
    }

    // 3. Text / HTML copies
    if (offered.contains(TextPlainUtf8Literal)) {
        selected.append(TextPlainUtf8Literal);
    } else if (offered.contains(TextPlainLiteral)) {
        selected.append(TextPlainLiteral);
    } else if (offered.contains(Utf8StringLiteral)) {
        selected.append(Utf8StringLiteral);
    }

    if (offered.contains(TextHtmlLiteral)) {
        selected.append(TextHtmlLiteral);
    }

    return selected;
}

QStringList WaylandCopyClient::buildOfferedMimeTypes(const QMimeData *mimeData)
{
    QStringList result;
    if (!mimeData) {
        return result;
    }

    auto appendUnique = [&result](const QString &mime) {
        if (!mime.isEmpty() && !result.contains(mime)) {
            result.append(mime);
        }
    };

    // Internal marker prevents self-echo reads when compositor notifies our device
    appendUnique(InternalMarkerMime);

    if (mimeData->hasImage()) {
        appendUnique(QStringLiteral("image/png"));
        appendUnique(QStringLiteral("image/jpeg"));
        appendUnique(QStringLiteral("image/bmp"));
    }

    if (mimeData->hasUrls()) {
        appendUnique(TextUriListLiteral);
        appendUnique(GnomeCopiedFilesLiteral);
        appendUnique(TextPlainUtf8Literal);
        appendUnique(TextPlainLiteral);
    }

    if (mimeData->hasHtml()) {
        appendUnique(TextHtmlLiteral);
    }

    if (mimeData->hasText() || mimeData->formats().contains(TextPlainLiteral)) {
        appendUnique(TextPlainUtf8Literal);
        appendUnique(TextPlainLiteral);
        appendUnique(Utf8StringLiteral);
    }

    for (const QString &fmt : mimeData->formats()) {
        if (fmt == ApplicationXQtImageLiteral || fmt == QStringLiteral("TIMESTAMP")) {
            continue;
        }
        if (fmt.contains(QLatin1Char('/'))) {
            appendUnique(fmt);
        }
    }

    return result;
}

void WaylandCopyClient::onDataOffered(DataControlOfferV1 *offer)
{
    if (!offer || !offer->isValid()) {
        delete offer;
        return;
    }

    const QStringList offered = offer->offeredMimeTypes();
    const QStringList toRead = selectMimeTypesToRead(offered);
    if (toRead.isEmpty()) {
        offer->deleteLater();
        return;
    }

    // Cancel any previous in-flight pipe reads and discard previous offer
    Q_EMIT dataOfferedNew();
    if (m_currentOffer) {
        m_currentOffer->deleteLater();
    }
    m_currentOffer = offer;
    m_curOfferToken = m_nextOfferToken++;
    m_curMimeTypes = toRead;

    if (m_pendingMimeData) {
        delete m_pendingMimeData;
    }
    m_pendingMimeData = new DMimeData();

    startReadTasks(toRead, offer);
}

void WaylandCopyClient::startReadTasks(const QStringList &mimeTypes, DataControlOfferV1 *offer)
{
    for (const QString &mimeType : mimeTypes) {
        auto *task = new ReadPipeDataTask(m_display, offer, m_curOfferToken, mimeType, this);
        connect(this, &WaylandCopyClient::dataOfferedNew, task, &ReadPipeDataTask::cancel);
        connect(task, &ReadPipeDataTask::dataReady, this, &WaylandCopyClient::taskDataReady);
        task->start();
    }
}

void WaylandCopyClient::taskDataReady(qint64 offerToken, const QString &mimeType, const QByteArray &data)
{
    if (offerToken != m_curOfferToken || !m_pendingMimeData) {
        return;
    }

    m_curMimeTypes.removeOne(mimeType);

    if (!data.isEmpty()) {
        m_pendingMimeData->setData(mimeType, data);
        if (mimeType == TextPlainUtf8Literal || mimeType == Utf8StringLiteral) {
            if (!m_pendingMimeData->hasText()) {
                m_pendingMimeData->setText(QString::fromUtf8(data));
            }
        } else if (mimeType == TextPlainLiteral) {
            m_pendingMimeData->setText(QString::fromUtf8(data));
        } else if (mimeType == TextHtmlLiteral) {
            m_pendingMimeData->setHtml(QString::fromUtf8(data));
        } else if (mimeType.startsWith(QStringLiteral("image/"))) {
            const QImage img = QImage::fromData(data);
            if (!img.isNull()) {
                m_pendingMimeData->setImageData(img);
            }
        }
    }

    if (m_curMimeTypes.isEmpty()) {
        m_curOfferToken = 0;
        if (m_mimeData) {
            m_mimeData->deleteLater();
        }
        m_mimeData = m_pendingMimeData;
        m_pendingMimeData = nullptr;

        if (!m_mimeData->formats().isEmpty()) {
            Q_EMIT dataChanged();
        }
    }
}

const QMimeData *WaylandCopyClient::mimeData() const
{
    return m_mimeData;
}

void WaylandCopyClient::setMimeData(QMimeData *mimeData)
{
    if (!mimeData) {
        return;
    }
    if (m_mimeData && m_mimeData != mimeData) {
        m_mimeData->deleteLater();
    }
    m_mimeData = mimeData;
    sendOffer();
}

void WaylandCopyClient::sendOffer()
{
    if (!m_display || !m_dataControlDeviceManager || !m_dataControlDevice || !m_mimeData) {
        return;
    }

    const QStringList offeredMimes = buildOfferedMimeTypes(m_mimeData);
    if (offeredMimes.size() <= 1) {
        // Only internal marker present; nothing meaningful to publish
        return;
    }

    if (m_copyControlSource) {
        m_copyControlSource->disconnect(this);
        m_copyControlSource->destroy();
        m_copyControlSource->deleteLater();
        m_copyControlSource = nullptr;
    }

    DataControlSourceV1 *source = m_dataControlDeviceManager->createDataSource(this);
    if (!source) {
        return;
    }

    connect(source, &DataControlSourceV1::sendDataRequested, this, &WaylandCopyClient::onSendDataRequest);
    connect(source, &DataControlSourceV1::cancelled, this, &WaylandCopyClient::onSourceCancelled);

    // Protocol requirement (wlr-data-control-unstable-v1 / wlroots):
    // ALL MIME types MUST be offered BEFORE calling set_selection()!
    for (const QString &mime : offeredMimes) {
        source->offer(mime);
    }

    m_copyControlSource = source;
    m_dataControlDevice->setSelection(0, m_copyControlSource);
    wl_display_flush(m_display);
    Q_EMIT selectionPublished();
}

void WaylandCopyClient::onSourceCancelled()
{
    auto *src = qobject_cast<DataControlSourceV1 *>(sender());
    if (src) {
        if (src == m_copyControlSource) {
            m_copyControlSource = nullptr;
        }
        src->deleteLater();
    }
}

void WaylandCopyClient::onSendDataRequest(const QString &mimeType, qint32 fd)
{
    if (fd < 0) {
        return;
    }
    const QByteArray payload = getByteArray(m_mimeData, mimeType);
    if (payload.size() > 65536) {
        // Avoid blocking the Wayland event loop when transferring large images
        QThreadPool::globalInstance()->start([fd, payload]() {
            writeAllAndClose(fd, payload);
        });
    } else {
        writeAllAndClose(fd, payload);
    }
}
