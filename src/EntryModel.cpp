#include "EntryModel.h"

#include <algorithm>

namespace ag {

EntryModel::EntryModel(QObject *parent) : QAbstractListModel(parent) {}

QHash<int, QByteArray> EntryModel::roleNames() const
{
    return {
        {IdRole, "entryId"},
        {TitleRole, "title"},
        {UsernameRole, "username"},
        {UrlRole, "url"},
        {GroupIdRole, "groupId"},
        {FavoriteRole, "favorite"},
        {TagsRole, "tags"},
        {CreatedRole, "createdAt"},
        {ModifiedRole, "modifiedAt"},
        {ExpiresRole, "expiresAt"},
        {HasTotpRole, "hasTotp"},
        {HasAttachmentsRole, "hasAttachments"},
        {AttachmentCountRole, "attachmentCount"},
    };
}

int EntryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

int EntryModel::dataIndexForRow(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return -1;
    return m_rows.at(row);
}

QVariant EntryModel::data(const QModelIndex &index, int role) const
{
    const int di = dataIndexForRow(index.row());
    if (di < 0 || !m_data)
        return {};
    const Entry &e = m_data->entries.at(di);
    switch (role) {
    case IdRole: return e.id.toString(QUuid::WithoutBraces);
    case TitleRole: return e.title;
    case UsernameRole: return e.username;
    case UrlRole: return e.url;
    case GroupIdRole: return e.groupId.toString(QUuid::WithoutBraces);
    case FavoriteRole: return e.favorite;
    case TagsRole: return e.tags;
    case CreatedRole: return e.createdAt;
    case ModifiedRole: return e.modifiedAt;
    case ExpiresRole: return e.expiresAt.isValid() ? e.expiresAt : QVariant{};
    case HasTotpRole: return !e.totpSecret.trimmed().isEmpty();
    case HasAttachmentsRole: return !e.attachments.empty();
    case AttachmentCountRole: return static_cast<int>(e.attachments.size());
    default: return {};
    }
}

bool EntryModel::matches(const Entry &e) const
{
    if (m_groupFilter == QStringLiteral("__fav__")) {
        if (!e.favorite)
            return false;
    } else if (m_groupFilter == QStringLiteral("__none__")) {
        if (!e.groupId.isNull())
            return false;
    } else if (!m_groupFilter.isEmpty()) {
        const QUuid want(m_groupFilter);
        if (e.groupId != want)
            return false;
    }
    if (m_search.isEmpty())
        return true;
    const QString needle = m_search.toLower();
    const auto contains = [&needle](const QString &s) {
        return s.toLower().contains(needle);
    };
    if (contains(e.title) || contains(e.username) || contains(e.url) || contains(e.notes))
        return true;
    for (const QString &t : e.tags)
        if (contains(t))
            return true;
    return false;
}

void EntryModel::rebuildFilter()
{
    QList<int> next;
    if (m_data) {
        for (int i = 0; i < m_data->entries.size(); ++i)
            if (matches(m_data->entries.at(i)))
                next.append(i);
    }
    std::stable_sort(next.begin(), next.end(), [this](int a, int b) {
        const Entry &ea = m_data->entries.at(a);
        const Entry &eb = m_data->entries.at(b);
        switch (m_sortMode) {
        case 1: return ea.modifiedAt > eb.modifiedAt;
        case 2: return ea.modifiedAt < eb.modifiedAt;
        default: {
            const int c = ea.title.compare(eb.title, Qt::CaseInsensitive);
            return c != 0 ? c < 0 : ea.username.compare(eb.username, Qt::CaseInsensitive) < 0;
        }
        }
    });
    m_rows = next;
}

void EntryModel::setSearchText(const QString &text)
{
    if (m_search == text)
        return;
    m_search = text;
    invalidate();
    emit filterChanged();
}

void EntryModel::setGroupFilter(const QString &groupId)
{
    if (m_groupFilter == groupId)
        return;
    m_groupFilter = groupId;
    invalidate();
    emit filterChanged();
}

void EntryModel::setSortMode(int mode)
{
    if (m_sortMode == mode)
        return;
    m_sortMode = mode;
    invalidate();
    emit filterChanged();
}

void EntryModel::invalidate()
{
    beginResetModel();
    rebuildFilter();
    endResetModel();
}

void EntryModel::entryChangedAt(int dataIndex)
{
    const int row = m_rows.indexOf(dataIndex);
    if (row < 0) {
        invalidate();
        return;
    }
    // Filter/sort membership may have changed; a cheap correctness-first
    // approach for edits is a reset (vaults are small; list animations are
    // handled by QML's ListView transitions on insert/remove below).
    invalidate();
}

namespace {
// Strict-weak display ordering, shared by filter rebuild and insertion.
bool displayBefore(const VaultData &data, int sortMode, int a, int b)
{
    const Entry &ea = data.entries.at(a);
    const Entry &eb = data.entries.at(b);
    switch (sortMode) {
    case 1: return ea.modifiedAt > eb.modifiedAt;
    case 2: return ea.modifiedAt < eb.modifiedAt;
    default: {
        const int c = ea.title.compare(eb.title, Qt::CaseInsensitive);
        return c != 0 ? c < 0 : ea.username.compare(eb.username, Qt::CaseInsensitive) < 0;
    }
    }
}
} // namespace

void EntryModel::entryInsertedAt(int dataIndex)
{
    // Called AFTER the entry was appended to VaultData::entries.
    if (!m_data || dataIndex < 0 || dataIndex >= m_data->entries.size()
        || !matches(m_data->entries.at(dataIndex))) {
        return;
    }
    int pos = 0;
    while (pos < m_rows.size()
           && displayBefore(*m_data, m_sortMode, m_rows.at(pos), dataIndex))
        ++pos;
    beginInsertRows({}, pos, pos);
    m_rows.insert(pos, dataIndex);
    endInsertRows();
}

void EntryModel::entryRemovedAt(int dataIndex)
{
    // Called BEFORE the entry is erased from VaultData::entries; every
    // stored index greater than dataIndex shifts down by one afterwards.
    const int row = m_rows.indexOf(dataIndex);
    if (row >= 0) {
        beginRemoveRows({}, row, row);
        m_rows.removeAt(row);
        endRemoveRows();
    }
    for (int &idx : m_rows)
        if (idx > dataIndex)
            --idx;
}

// --- GroupModel --------------------------------------------------------------

GroupModel::GroupModel(QObject *parent) : QAbstractListModel(parent) {}

QHash<int, QByteArray> GroupModel::roleNames() const
{
    return {{IdRole, "groupId"}, {NameRole, "name"}, {CountRole, "count"}};
}

int GroupModel::rowCount(const QModelIndex &parent) const
{
    return (parent.isValid() || !m_data) ? 0 : m_data->groups.size();
}

QVariant GroupModel::data(const QModelIndex &index, int role) const
{
    if (!m_data || index.row() < 0 || index.row() >= m_data->groups.size())
        return {};
    const Group &g = m_data->groups.at(index.row());
    switch (role) {
    case IdRole: return g.id.toString(QUuid::WithoutBraces);
    case NameRole: return g.name;
    case CountRole: {
        int n = 0;
        for (const Entry &e : m_data->entries)
            if (e.groupId == g.id)
                ++n;
        return n;
    }
    default: return {};
    }
}

void GroupModel::invalidate()
{
    beginResetModel();
    endResetModel();
}

} // namespace ag
