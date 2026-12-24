#pragma once

#include "backup_plan.h"

namespace Zalos::Core::Backup {

struct StoreSettings {
    QString endpoint;
    QString region;
    QString bucket;
    QString prefix;
    QString accessKey;
    bool pathStyle{true};
    bool allowPlainHttp{false};
};

struct AccountState {
    bool configured{false};
    StoreSettings store;
    QString machine;
    WriterMarks writer;
    QSet<QString> hidden;
    QSet<QString> purge;
    QSet<QString> keep;
    qint64 lastSuccess{0};
    qint64 nextExpiry{0};
    int messages{0};
    bool collectPending{false};
};

AccountState loadState(const QString& directory);
bool saveState(const QString& directory, const AccountState& state);
void takeNewMachine(AccountState& state);
bool makePrivateDir(const QString& path);
bool emptyPrivateDir(const QString& path);

}
