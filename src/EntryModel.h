#pragma once

#include "Vault.h"

#include <QAbstractListModel>

namespace ag {

// Filtered/sorted view over VaultManager's entry list.
// Passwords are deliberately NOT exposed through this model: QML asks
// VaultManager for a password only at copy/reveal time, so secrets do not
// sit in JS-visible model data for every row.
class EntryModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(QString searchText READ searchText WRITE setSearchText NOTIFY filterChanged)
    Q_PROPERTY(QString groupFilter READ groupFilter WRITE setGroupFilter NOTIFY filterChanged)
    Q_PROPERTY(int sortMode READ sortMode WRITE setSortMode NOTIFY filterChanged)

public:
    enum Role {
        IdRole = Qt::UserRole + 1,
        TitleRole,
        UsernameRole,
        UrlRole,
        GroupIdRole,
        FavoriteRole,
        TagsRole,
        CreatedRole,
        ModifiedRole,
        ExpiresRole,
        HasTotpRole,
        HasAttachmentsRole,
        AttachmentCountRole,
    };

    explicit EntryModel(QObject *parent = nullptr);

    void setDataSource(const VaultData *data) { m_data = data; }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString searchText() const { return m_search; }
    void setSearchText(const QString &text);
    QString groupFilter() const { return m_groupFilter; }
    void setGroupFilter(const QString &groupId); // "" = all, "__fav__" = favourites
    int sortMode() const { return m_sortMode; }
    void setSortMode(int mode); // 0 title, 1 recent, 2 oldest

    // Called by VaultManager after the underlying data changed.
    void invalidate();
    void entryChangedAt(int dataIndex);
    void entryInsertedAt(int dataIndex);
    void entryRemovedAt(int dataIndex);

    // Maps a visible row -> index into VaultData::entries (-1 if invalid).
    int dataIndexForRow(int row) const;

signals:
    void filterChanged();

private:
    void rebuildFilter();
    bool matches(const Entry &e) const;

    const VaultData *m_data = nullptr;
    QList<int> m_rows; // data indexes, in display order
    QString m_search;
    QString m_groupFilter;
    int m_sortMode = 0;
};

// Flat group list with live entry counts.
class GroupModel final : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, CountRole };
    explicit GroupModel(QObject *parent = nullptr);
    void setDataSource(const VaultData *data) { m_data = data; }

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void invalidate();

private:
    const VaultData *m_data = nullptr;
};

} // namespace ag
