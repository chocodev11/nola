#include "search_history_model.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Zalos::Core::Models {

SearchHistoryModel::SearchHistoryModel(Save save, QObject* parent) : QAbstractListModel(parent), m_save(std::move(save)) {}

int SearchHistoryModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : int(m_entries.size());
}

QVariant SearchHistoryModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= m_entries.size()) return {};
    const Entry& entry = m_entries.at(index.row());
    switch (role) {
    case ConvIdRole: return entry.convId;
    case TitleRole: return entry.title;
    case AvatarRole: return entry.avatar;
    case IsGroupRole: return entry.isGroup;
    default: return {};
    }
}

QHash<int, QByteArray> SearchHistoryModel::roleNames() const {
    static const QHash<int, QByteArray> kRoles{
        {ConvIdRole, "convId"}, {TitleRole, "title"}, {AvatarRole, "avatar"}, {IsGroupRole, "isGroup"}};
    return kRoles;
}

void SearchHistoryModel::load(const QString& json) {
    QList<Entry> entries;
    const QJsonArray saved = QJsonDocument::fromJson(json.toUtf8()).array();
    for (const QJsonValue& value : saved) {
        const QJsonObject item = value.toObject();
        entries.append({item.value(QLatin1String("id")).toString(), item.value(QLatin1String("title")).toString(),
                        item.value(QLatin1String("avatar")).toString(), item.value(QLatin1String("group")).toBool()});
    }
    apply(std::move(entries));
}

void SearchHistoryModel::add(const Entry& entry) {
    if (entry.title.isEmpty()) return;
    QList<Entry> entries = m_entries;
    entries.removeIf([&entry](const Entry& old) {
        return old.convId == entry.convId
            && (!entry.convId.isEmpty() || old.title.compare(entry.title, Qt::CaseInsensitive) == 0);
    });
    entries.prepend(entry);
    if (entries.size() > kMaxEntries) entries.resize(kMaxEntries);
    apply(std::move(entries));
    save();
}

void SearchHistoryModel::drop(const QSet<QString>& convIds) {
    QList<Entry> entries = m_entries;
    if (entries.removeIf([&convIds](const Entry& entry) { return convIds.contains(entry.convId); }) == 0) return;
    apply(std::move(entries));
    save();
}

void SearchHistoryModel::remove(int row) {
    if (row < 0 || row >= m_entries.size()) return;
    beginRemoveRows({}, row, row);
    m_entries.removeAt(row);
    endRemoveRows();
    emit countChanged();
    save();
}

void SearchHistoryModel::clear() {
    apply({});
    save();
}

void SearchHistoryModel::apply(QList<Entry> entries) {
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
    emit countChanged();
}

void SearchHistoryModel::save() const {
    QJsonArray saved;
    for (const Entry& entry : m_entries)
        saved.append(QJsonObject{{QStringLiteral("id"), entry.convId}, {QStringLiteral("title"), entry.title},
                                 {QStringLiteral("avatar"), entry.avatar}, {QStringLiteral("group"), entry.isGroup}});
    m_save(QString::fromUtf8(QJsonDocument(saved).toJson(QJsonDocument::Compact)));
}

}
