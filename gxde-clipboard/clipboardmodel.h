// SPDX-FileCopyrightText: 2018 - 2026 UnionTech Software Technology Co., Ltd. & GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLIPBOARDMODEL_H
#define CLIPBOARDMODEL_H

#include <QAbstractListModel>
#include <QDBusServiceWatcher>
#include <QImage>
#include <QList>
#include <QTimer>
#include <QUrl>

#include "dbus/clipboardloaderinterface.h"
#include "itemdata.h"

class ClipboardImageProvider;

using ClipboardLoader = com::deepin::dde::ClipboardLoader;

class ClipboardModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(int pinnedCount READ pinnedCount NOTIFY countChanged)
    Q_PROPERTY(int unpinnedCount READ unpinnedCount NOTIFY countChanged)

public:
    enum Roles {
        ItemIdRole = Qt::UserRole + 1,
        TypeRole,
        TypeNameRole,
        TitleRole,
        SubTitleRole,
        TextRole,
        PreviewTextRole,
        IsHtmlRole,
        IsLongTextRole,
        TimeTextRole,
        TimestampRole,
        PinnedRole,
        EnabledRole,
        ImageSourceRole,
        ImageWidthRole,
        ImageHeightRole,
        FileCountRole,
        FileNamesRole,
        FileDirectoryRole,
        FileUrlsRole,
        FileIconSourcesRole,
        HasImageThumbnailRole
    };
    Q_ENUM(Roles)

    explicit ClipboardModel(ClipboardImageProvider *imageProvider = nullptr,
                            bool monitorSystem = true,
                            QObject *parent = nullptr);
    ~ClipboardModel() override;

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return m_items.size(); }
    int pinnedCount() const;
    int unpinnedCount() const { return m_items.size() - pinnedCount(); }

    const QList<ItemData *> &items() const { return m_items; }
    ItemData *itemAt(int row) const;
    ItemData *itemById(quint64 id) const;
    int indexOfId(quint64 id) const;

    bool ingestBuffer(const QByteArray &buf);
    bool ingestMimeData(const QMimeData *mimeData);

    Q_INVOKABLE quint64 addTextItem(const QString &text, const QString &html = QString());
    Q_INVOKABLE quint64 addImageItem(const QImage &image);
    Q_INVOKABLE quint64 addFileItem(const QList<QUrl> &urls);

public Q_SLOTS:
    void clear();
    void clearUnpinned();
    void clearAction();
    bool removeAt(int row);
    bool removeById(quint64 id);
    bool moveItem(int fromRow, int toRow);
    bool moveItemById(quint64 id, int toRow);
    bool togglePin(int row);
    bool setPinned(int row, bool pinned);
    bool setPinnedById(quint64 id, bool pinned);
    bool activateAt(int row);
    bool activateById(quint64 id);
    void refreshTimestamps();

Q_SIGNALS:
    void countChanged();
    void dataReborn();
    void itemActivated(quint64 id);

private Q_SLOTS:
    void onLoaderDataComing(const QByteArray &buf);
    void onSystemClipboardChanged();
    void checkLoaderConnection();

private:
    bool insertOrDeduplicate(ItemData *newItem);
    void enforceHistoryLimit();
    int findByFingerprint(const QString &fingerprint) const;
    void moveItemRow(int fromRow, int toRow);
    void writeToClipboard(ItemData *item);

    QList<ItemData *> m_items;
    ClipboardImageProvider *m_imageProvider = nullptr;
    ClipboardLoader *m_loaderInter = nullptr;
    QDBusServiceWatcher *m_loaderWatcher = nullptr;
    QTimer *m_loaderRetryTimer = nullptr;
    QTimer *m_timeRefreshTimer = nullptr;
    quint64 m_nextId = 1;
    bool m_monitorSystem = true;
    bool m_loaderConnected = false;
    bool m_ignoreOwnClipboardChange = false;
};

#endif // CLIPBOARDMODEL_H
