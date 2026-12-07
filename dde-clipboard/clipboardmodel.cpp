// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboardmodel.h"

#include "clipboardimageprovider.h"
#include "constants.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QGuiApplication>

namespace {
const QString LoaderService = QStringLiteral("org.deepin.dde.ClipboardLoader1");
const QString LoaderPath = QStringLiteral("/org/deepin/dde/ClipboardLoader1");
} // namespace

ClipboardModel::ClipboardModel(ClipboardImageProvider *imageProvider,
                               bool monitorSystem,
                               QObject *parent)
    : QAbstractListModel(parent)
    , m_imageProvider(imageProvider)
    , m_timeRefreshTimer(new QTimer(this))
    , m_monitorSystem(monitorSystem)
{
    m_timeRefreshTimer->setInterval(60 * 1000);
    connect(m_timeRefreshTimer, &QTimer::timeout, this, &ClipboardModel::refreshTimestamps);
    m_timeRefreshTimer->start();

    if (m_monitorSystem) {
        if (QGuiApplication::instance() && QGuiApplication::clipboard()) {
            connect(QGuiApplication::clipboard(), &QClipboard::dataChanged,
                    this, &ClipboardModel::onSystemClipboardChanged);
        }

        m_loaderInter = new ClipboardLoader(LoaderService, LoaderPath, QDBusConnection::sessionBus(), this);
        m_loaderWatcher = new QDBusServiceWatcher(
            LoaderService, QDBusConnection::sessionBus(),
            QDBusServiceWatcher::WatchForRegistration | QDBusServiceWatcher::WatchForUnregistration,
            this);

        connect(m_loaderWatcher, &QDBusServiceWatcher::serviceRegistered, this, [this]() {
            checkLoaderConnection();
        });
        connect(m_loaderWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this]() {
            m_loaderConnected = false;
        });

        m_loaderRetryTimer = new QTimer(this);
        m_loaderRetryTimer->setInterval(1500);
        connect(m_loaderRetryTimer, &QTimer::timeout, this, &ClipboardModel::checkLoaderConnection);
        checkLoaderConnection();
        if (!m_loaderConnected) {
            m_loaderRetryTimer->start();
        }
    }
}

ClipboardModel::~ClipboardModel()
{
    qDeleteAll(m_items);
    m_items.clear();
}

int ClipboardModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return m_items.size();
}

QVariant ClipboardModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) {
        return {};
    }

    const ItemData *item = m_items.at(index.row());
    switch (role) {
    case ItemIdRole:
        return QVariant::fromValue<qulonglong>(item->id());
    case TypeRole:
        return static_cast<int>(item->type());
    case TypeNameRole:
        switch (item->type()) {
        case Text: return QStringLiteral("text");
        case Image: return QStringLiteral("image");
        case File: return QStringLiteral("file");
        default: return QStringLiteral("unknown");
        }
    case TitleRole:
        return item->title();
    case SubTitleRole:
        return item->subTitle();
    case TextRole:
        return item->text();
    case PreviewTextRole:
        return item->previewText();
    case IsHtmlRole:
        return item->isHtml();
    case IsLongTextRole:
        return item->isLongText();
    case TimeTextRole:
        return item->relativeTimeString();
    case TimestampRole:
        return item->time().toMSecsSinceEpoch();
    case PinnedRole:
        return item->isPinned();
    case EnabledRole:
        return item->dataEnabled();
    case ImageSourceRole:
        if (item->hasImageThumbnail()) {
            return QStringLiteral("image://clipboard/%1").arg(item->id());
        }
        return QString();
    case ImageWidthRole:
        return item->pixSize().width();
    case ImageHeightRole:
        return item->pixSize().height();
    case FileCountRole:
        return item->urls().size();
    case FileNamesRole:
        return item->fileNames();
    case FileDirectoryRole:
        return item->fileDirectory();
    case FileUrlsRole: {
        QStringList list;
        list.reserve(item->urls().size());
        for (const QUrl &u : item->urls()) {
            list.append(u.toString());
        }
        return list;
    }
    case FileIconSourcesRole: {
        QStringList sources;
        if (item->type() == File) {
            const int iconCount = qMin(3, item->urls().size());
            sources.reserve(iconCount);
            for (int i = 0; i < iconCount; ++i) {
                sources.append(QStringLiteral("image://clipboard/%1/file/%2").arg(item->id()).arg(i));
            }
        }
        return sources;
    }
    case HasImageThumbnailRole:
        return item->hasImageThumbnail();
    default:
        return {};
    }
}

QHash<int, QByteArray> ClipboardModel::roleNames() const
{
    return {
        {ItemIdRole, "itemId"},
        {TypeRole, "itemType"},
        {TypeNameRole, "typeName"},
        {TitleRole, "title"},
        {SubTitleRole, "subTitle"},
        {TextRole, "text"},
        {PreviewTextRole, "previewText"},
        {IsHtmlRole, "isHtml"},
        {IsLongTextRole, "isLongText"},
        {TimeTextRole, "timeText"},
        {TimestampRole, "timestamp"},
        {PinnedRole, "pinned"},
        {EnabledRole, "itemEnabled"},
        {ImageSourceRole, "imageSource"},
        {ImageWidthRole, "imageWidth"},
        {ImageHeightRole, "imageHeight"},
        {FileCountRole, "fileCount"},
        {FileNamesRole, "fileNames"},
        {FileDirectoryRole, "fileDirectory"},
        {FileUrlsRole, "fileUrls"},
        {FileIconSourcesRole, "fileIconSources"},
        {HasImageThumbnailRole, "hasImageThumbnail"},
    };
}

int ClipboardModel::pinnedCount() const
{
    int count = 0;
    for (const ItemData *item : m_items) {
        if (item->isPinned()) {
            ++count;
        } else {
            break;
        }
    }
    return count;
}

ItemData *ClipboardModel::itemAt(int row) const
{
    if (row < 0 || row >= m_items.size()) {
        return nullptr;
    }
    return m_items.at(row);
}

ItemData *ClipboardModel::itemById(quint64 id) const
{
    return itemAt(indexOfId(id));
}

int ClipboardModel::indexOfId(quint64 id) const
{
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i)->id() == id) {
            return i;
        }
    }
    return -1;
}

bool ClipboardModel::ingestBuffer(const QByteArray &buf)
{
    auto *item = new ItemData(m_nextId++, buf, this);
    if (!item->isValid()) {
        delete item;
        return false;
    }
    return insertOrDeduplicate(item);
}

bool ClipboardModel::ingestMimeData(const QMimeData *mimeData)
{
    if (!mimeData || mimeData->formats().isEmpty()) {
        return false;
    }
    if (mimeData->formats().contains(QStringLiteral("uos/remote-copy"))) {
        return false;
    }
    if (mimeData->data(QStringLiteral("FROM_DEEPIN_CLIPBOARD_MANAGER")) == "1") {
        return false;
    }

    auto *item = new ItemData(m_nextId++, mimeData, this);
    if (!item->isValid()) {
        delete item;
        return false;
    }
    return insertOrDeduplicate(item);
}

quint64 ClipboardModel::addTextItem(const QString &text, const QString &html)
{
    ItemData *item = ItemData::createText(m_nextId++, text, html, this);
    if (!item) {
        return 0;
    }
    const QString fp = item->fingerprint();
    if (!insertOrDeduplicate(item)) {
        return 0;
    }
    const int idx = findByFingerprint(fp);
    return (idx >= 0) ? m_items.at(idx)->id() : 0;
}

quint64 ClipboardModel::addImageItem(const QImage &image)
{
    ItemData *item = ItemData::createImage(m_nextId++, image, QUrl(), this);
    if (!item) {
        return 0;
    }
    const QString fp = item->fingerprint();
    if (!insertOrDeduplicate(item)) {
        return 0;
    }
    const int idx = findByFingerprint(fp);
    return (idx >= 0) ? m_items.at(idx)->id() : 0;
}

quint64 ClipboardModel::addFileItem(const QList<QUrl> &urls)
{
    ItemData *item = ItemData::createFiles(m_nextId++, urls, this);
    if (!item) {
        return 0;
    }
    const QString fp = item->fingerprint();
    if (!insertOrDeduplicate(item)) {
        return 0;
    }
    const int idx = findByFingerprint(fp);
    return (idx >= 0) ? m_items.at(idx)->id() : 0;
}

void ClipboardModel::clear()
{
    if (m_items.isEmpty()) {
        return;
    }
    beginResetModel();
    if (m_imageProvider) {
        m_imageProvider->clear();
    }
    qDeleteAll(m_items);
    m_items.clear();
    endResetModel();
    Q_EMIT countChanged();
}

void ClipboardModel::clearUnpinned()
{
    const int startRow = pinnedCount();
    if (startRow >= m_items.size()) {
        return;
    }

    beginRemoveRows(QModelIndex(), startRow, m_items.size() - 1);
    while (m_items.size() > startRow) {
        ItemData *item = m_items.takeLast();
        if (m_imageProvider) {
            m_imageProvider->unregisterItem(item->id());
        }
        item->deleteLater();
    }
    endRemoveRows();
    Q_EMIT countChanged();
}

void ClipboardModel::clearAction()
{
    if (unpinnedCount() > 0) {
        clearUnpinned();
    } else {
        clear();
    }
}

bool ClipboardModel::removeAt(int row)
{
    if (row < 0 || row >= m_items.size()) {
        return false;
    }

    beginRemoveRows(QModelIndex(), row, row);
    ItemData *item = m_items.takeAt(row);
    if (m_imageProvider) {
        m_imageProvider->unregisterItem(item->id());
    }
    endRemoveRows();

    item->deleteLater();
    Q_EMIT countChanged();
    return true;
}

bool ClipboardModel::removeById(quint64 id)
{
    return removeAt(indexOfId(id));
}

bool ClipboardModel::moveItem(int fromRow, int toRow)
{
    if (fromRow < 0 || fromRow >= m_items.size()) {
        return false;
    }
    toRow = qBound(0, toRow, m_items.size() - 1);
    if (fromRow == toRow) {
        return false;
    }

    ItemData *item = m_items.at(fromRow);
    const int currentPinned = pinnedCount();
    const bool wasPinned = item->isPinned();
    bool newPinned = wasPinned;

    // Preserve contiguous pinned-at-top invariant while allowing seamless drag across sections:
    // - Dragging an unpinned item into [0 .. currentPinned - 1] pins it.
    // - Dragging a pinned item to >= currentPinned unpins it.
    if (!wasPinned && toRow < currentPinned) {
        newPinned = true;
    } else if (wasPinned && toRow >= currentPinned) {
        newPinned = false;
    }

    moveItemRow(fromRow, toRow);

    if (newPinned != wasPinned) {
        item->setPinned(newPinned);
        const int finalRow = m_items.indexOf(item);
        if (finalRow >= 0) {
            const QModelIndex idx = index(finalRow);
            Q_EMIT dataChanged(idx, idx, {PinnedRole});
        }
        Q_EMIT countChanged();
    }

    return true;
}

bool ClipboardModel::moveItemById(quint64 id, int toRow)
{
    return moveItem(indexOfId(id), toRow);
}

bool ClipboardModel::togglePin(int row)
{
    ItemData *item = itemAt(row);
    if (!item) {
        return false;
    }
    return setPinned(row, !item->isPinned());
}

bool ClipboardModel::setPinned(int row, bool pinned)
{
    ItemData *item = itemAt(row);
    if (!item || item->isPinned() == pinned) {
        return false;
    }

    item->setPinned(pinned);

    int targetRow = 0;
    if (pinned) {
        targetRow = 0;
    } else {
        // Place back in unpinned partition in reverse-chronological order
        int firstUnpinned = 0;
        for (int i = 0; i < m_items.size(); ++i) {
            if (i == row) {
                continue;
            }
            if (m_items.at(i)->isPinned()) {
                ++firstUnpinned;
            } else {
                break;
            }
        }
        targetRow = firstUnpinned;
        for (int i = firstUnpinned; i < m_items.size(); ++i) {
            const int srcIdx = (i >= row) ? (i + 1) : i;
            if (srcIdx >= m_items.size()) {
                break;
            }
            if (m_items.at(srcIdx)->time() > item->time()) {
                targetRow = i + 1;
            } else {
                break;
            }
        }
    }

    moveItemRow(row, targetRow);
    const int finalRow = m_items.indexOf(item);
    if (finalRow >= 0) {
        const QModelIndex idx = index(finalRow);
        Q_EMIT dataChanged(idx, idx, {PinnedRole});
    }
    Q_EMIT countChanged();
    return true;
}

bool ClipboardModel::setPinnedById(quint64 id, bool pinned)
{
    return setPinned(indexOfId(id), pinned);
}

bool ClipboardModel::activateAt(int row)
{
    ItemData *item = itemAt(row);
    if (!item) {
        return false;
    }
    if (!item->dataEnabled()) {
        return false;
    }

    if (item->type() == File && !item->recheckFileAvailability()) {
        const QModelIndex idx = index(row);
        Q_EMIT dataChanged(idx, idx, {EnabledRole, SubTitleRole});
        return false;
    }

    writeToClipboard(item);

    item->setTime(QDateTime::currentDateTime());
    const int targetRow = item->isPinned() ? 0 : pinnedCount();
    if (row != targetRow) {
        moveItemRow(row, targetRow);
    }
    const int finalRow = m_items.indexOf(item);
    if (finalRow >= 0) {
        const QModelIndex idx = index(finalRow);
        Q_EMIT dataChanged(idx, idx, {TimeTextRole, TimestampRole});
    }

    Q_EMIT itemActivated(item->id());
    Q_EMIT dataReborn();
    return true;
}

bool ClipboardModel::activateById(quint64 id)
{
    return activateAt(indexOfId(id));
}

void ClipboardModel::refreshTimestamps()
{
    if (m_items.isEmpty()) {
        return;
    }
    Q_EMIT dataChanged(index(0), index(m_items.size() - 1), {TimeTextRole});
}

void ClipboardModel::onLoaderDataComing(const QByteArray &buf)
{
    ingestBuffer(buf);
}

void ClipboardModel::onSystemClipboardChanged()
{
    if (m_loaderConnected) {
        return;
    }
    if (m_ignoreOwnClipboardChange) {
        m_ignoreOwnClipboardChange = false;
        return;
    }
    if (!QGuiApplication::clipboard()) {
        return;
    }
    ingestMimeData(QGuiApplication::clipboard()->mimeData());
}

void ClipboardModel::checkLoaderConnection()
{
    if (!m_loaderInter) {
        return;
    }
    auto *iface = QDBusConnection::sessionBus().interface();
    const bool registered = iface && iface->isServiceRegistered(LoaderService);
    if (registered && m_loaderInter->isValid()) {
        if (!m_loaderConnected) {
            connect(m_loaderInter, &ClipboardLoader::dataComing,
                    this, &ClipboardModel::onLoaderDataComing, Qt::UniqueConnection);
            m_loaderConnected = true;
        }
        if (m_loaderRetryTimer) {
            m_loaderRetryTimer->stop();
        }
    } else {
        m_loaderConnected = false;
    }
}

bool ClipboardModel::insertOrDeduplicate(ItemData *newItem)
{
    if (!newItem || !newItem->isValid()) {
        delete newItem;
        return false;
    }

    const int existingRow = findByFingerprint(newItem->fingerprint());
    if (existingRow >= 0) {
        ItemData *existing = m_items.at(existingRow);
        existing->setTime(newItem->time());
        existing->setDataEnabled(true);
        const int targetRow = existing->isPinned() ? 0 : pinnedCount();
        if (existingRow != targetRow) {
            moveItemRow(existingRow, targetRow);
        }
        const int finalRow = m_items.indexOf(existing);
        if (finalRow >= 0) {
            const QModelIndex idx = index(finalRow);
            Q_EMIT dataChanged(idx, idx, {TimeTextRole, TimestampRole, EnabledRole, SubTitleRole});
        }
        delete newItem;
        return true;
    }

    const int insertRow = pinnedCount();
    beginInsertRows(QModelIndex(), insertRow, insertRow);
    m_items.insert(insertRow, newItem);
    if (m_imageProvider) {
        m_imageProvider->registerItem(newItem);
    }
    endInsertRows();

    enforceHistoryLimit();
    Q_EMIT countChanged();
    return true;
}

void ClipboardModel::enforceHistoryLimit()
{
    const int pinned = pinnedCount();
    while (m_items.size() > MaxHistoryItems && m_items.size() > pinned) {
        const int lastRow = m_items.size() - 1;
        beginRemoveRows(QModelIndex(), lastRow, lastRow);
        ItemData *oldItem = m_items.takeAt(lastRow);
        if (m_imageProvider) {
            m_imageProvider->unregisterItem(oldItem->id());
        }
        endRemoveRows();
        oldItem->deleteLater();
    }
}

int ClipboardModel::findByFingerprint(const QString &fingerprint) const
{
    if (fingerprint.isEmpty()) {
        return -1;
    }
    for (int i = 0; i < m_items.size(); ++i) {
        if (m_items.at(i)->fingerprint() == fingerprint) {
            return i;
        }
    }
    return -1;
}

void ClipboardModel::moveItemRow(int fromRow, int toRow)
{
    if (fromRow < 0 || fromRow >= m_items.size()) {
        return;
    }
    toRow = qBound(0, toRow, m_items.size() - 1);
    if (fromRow == toRow) {
        return;
    }

    const int destRow = (toRow > fromRow) ? (toRow + 1) : toRow;
    if (!beginMoveRows(QModelIndex(), fromRow, fromRow, QModelIndex(), destRow)) {
        return;
    }
    m_items.move(fromRow, toRow);
    endMoveRows();
}

void ClipboardModel::writeToClipboard(ItemData *item)
{
    if (!item) {
        return;
    }

    if (m_loaderConnected && m_loaderInter && m_loaderInter->isValid()) {
        m_loaderInter->dataReborned(item->toLoaderBuffer());
        return;
    }

    if (QGuiApplication::instance() && QGuiApplication::clipboard()) {
        QMimeData *mime = item->toMimeData();
        m_ignoreOwnClipboardChange = true;
        QGuiApplication::clipboard()->setMimeData(mime);
        QTimer::singleShot(150, this, [this]() {
            m_ignoreOwnClipboardChange = false;
        });
    }
}
