// SPDX-FileCopyrightText: 2026 GXDE OS Contributors
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef CLIPBOARDFILTERMODEL_H
#define CLIPBOARDFILTERMODEL_H

#include <QSortFilterProxyModel>
#include <QString>

#include "clipboardmodel.h"

class ClipboardFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY searchTextChanged)
    Q_PROPERTY(int typeFilter READ typeFilter WRITE setTypeFilter NOTIFY typeFilterChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    explicit ClipboardFilterModel(QObject *parent = nullptr);

    void setClipboardModel(ClipboardModel *model);
    ClipboardModel *clipboardModel() const { return m_sourceModel; }

    QString searchText() const { return m_searchText; }
    void setSearchText(const QString &text);

    int typeFilter() const { return m_typeFilter; }
    void setTypeFilter(int type);

    int count() const { return rowCount(); }

    Q_INVOKABLE bool activateRow(int proxyRow);
    Q_INVOKABLE bool togglePinRow(int proxyRow);
    Q_INVOKABLE bool removeRow(int proxyRow);
    Q_INVOKABLE bool moveRow(int fromProxyRow, int toProxyRow);

Q_SIGNALS:
    void searchTextChanged();
    void typeFilterChanged();
    void countChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    int mapRowToSource(int proxyRow) const;

    ClipboardModel *m_sourceModel = nullptr;
    QString m_searchText;
    int m_typeFilter = 0; // 0 = All, 1 = Text, 2 = Image, 3 = File
};

#endif // CLIPBOARDFILTERMODEL_H
