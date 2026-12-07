// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clipboardfiltermodel.h"

ClipboardFilterModel::ClipboardFilterModel(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
    connect(this, &QAbstractItemModel::rowsInserted, this, &ClipboardFilterModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &ClipboardFilterModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &ClipboardFilterModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &ClipboardFilterModel::countChanged);
}

void ClipboardFilterModel::setClipboardModel(ClipboardModel *model)
{
    if (m_sourceModel == model) {
        return;
    }
    m_sourceModel = model;
    setSourceModel(model);
    Q_EMIT countChanged();
}

void ClipboardFilterModel::setSearchText(const QString &text)
{
    if (m_searchText == text) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    beginFilterChange();
    m_searchText = text;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    m_searchText = text;
    invalidateFilter();
#endif
    Q_EMIT searchTextChanged();
    Q_EMIT countChanged();
}

void ClipboardFilterModel::setTypeFilter(int type)
{
    if (m_typeFilter == type) {
        return;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    beginFilterChange();
    m_typeFilter = type;
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    m_typeFilter = type;
    invalidateFilter();
#endif
    Q_EMIT typeFilterChanged();
    Q_EMIT countChanged();
}

bool ClipboardFilterModel::activateRow(int proxyRow)
{
    if (!m_sourceModel) {
        return false;
    }
    const int srcRow = mapRowToSource(proxyRow);
    return (srcRow >= 0) && m_sourceModel->activateAt(srcRow);
}

bool ClipboardFilterModel::togglePinRow(int proxyRow)
{
    if (!m_sourceModel) {
        return false;
    }
    const int srcRow = mapRowToSource(proxyRow);
    return (srcRow >= 0) && m_sourceModel->togglePin(srcRow);
}

bool ClipboardFilterModel::removeRow(int proxyRow)
{
    if (!m_sourceModel) {
        return false;
    }
    const int srcRow = mapRowToSource(proxyRow);
    return (srcRow >= 0) && m_sourceModel->removeAt(srcRow);
}

bool ClipboardFilterModel::moveRow(int fromProxyRow, int toProxyRow)
{
    if (!m_sourceModel || fromProxyRow == toProxyRow) {
        return false;
    }
    const int srcFrom = mapRowToSource(fromProxyRow);
    const int srcTo = mapRowToSource(toProxyRow);
    if (srcFrom < 0 || srcTo < 0) {
        return false;
    }
    return m_sourceModel->moveItem(srcFrom, srcTo);
}

bool ClipboardFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    if (!m_sourceModel) {
        return false;
    }
    const QModelIndex idx = m_sourceModel->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) {
        return false;
    }

    if (m_typeFilter != 0) {
        const int itemType = m_sourceModel->data(idx, ClipboardModel::TypeRole).toInt();
        if (itemType != m_typeFilter) {
            return false;
        }
    }

    const QString query = m_searchText.trimmed();
    if (query.isEmpty()) {
        return true;
    }

    const QString text = m_sourceModel->data(idx, ClipboardModel::TextRole).toString();
    if (text.contains(query, Qt::CaseInsensitive)) {
        return true;
    }

    const QString title = m_sourceModel->data(idx, ClipboardModel::TitleRole).toString();
    if (title.contains(query, Qt::CaseInsensitive)) {
        return true;
    }

    const QString subTitle = m_sourceModel->data(idx, ClipboardModel::SubTitleRole).toString();
    if (subTitle.contains(query, Qt::CaseInsensitive)) {
        return true;
    }

    const QString dir = m_sourceModel->data(idx, ClipboardModel::FileDirectoryRole).toString();
    if (dir.contains(query, Qt::CaseInsensitive)) {
        return true;
    }

    const QStringList fileNames = m_sourceModel->data(idx, ClipboardModel::FileNamesRole).toStringList();
    for (const QString &name : fileNames) {
        if (name.contains(query, Qt::CaseInsensitive)) {
            return true;
        }
    }

    return false;
}

int ClipboardFilterModel::mapRowToSource(int proxyRow) const
{
    if (proxyRow < 0 || proxyRow >= rowCount()) {
        return -1;
    }
    const QModelIndex src = mapToSource(index(proxyRow, 0));
    return src.isValid() ? src.row() : -1;
}
