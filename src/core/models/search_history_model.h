#pragma once

#include <QtQml/qqmlregistration.h>

#include <QAbstractListModel>
#include <QList>
#include <QSet>

#include <functional>

namespace Zalos::Core::Models {

class SearchHistoryModel : public QAbstractListModel {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(int count READ count NOTIFY countChanged FINAL)

public:
    struct Entry {
        QString convId;
        QString title;
        QString avatar;
        bool isGroup{false};
    };
    enum Roles { ConvIdRole = Qt::UserRole + 1, TitleRole, AvatarRole, IsGroupRole };
    static constexpr int kMaxEntries = 20;

    using Save = std::function<void(const QString& json)>;
    explicit SearchHistoryModel(Save save, QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_entries.size()); }

    void load(const QString& json);
    void add(const Entry& entry);
    void drop(const QSet<QString>& convIds);
    Q_INVOKABLE void remove(int row);
    Q_INVOKABLE void clear();

signals:
    void countChanged();

private:
    void apply(QList<Entry> entries);
    void save() const;

    Save m_save;
    QList<Entry> m_entries;
};

}
