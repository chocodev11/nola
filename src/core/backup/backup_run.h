#pragma once

#include "backup_objects.h"
#include "backup_state.h"

#include <QHash>

namespace Zalos::Core::Backup {

struct Loss {
    QString month;
    int before{0};
    int after{0};
};

struct RunInput {
    QString directory;
    QString dbPath;
    QString ownerUid;
    QSet<QString> hidden;
    QHash<QString, int> confirmed;
    std::function<void(double)> progress;
};

struct RunResult {
    Status status;
    QVector<Loss> losses;
    QVector<DirtyMark> marks;
    int damaged{0};
    int waitingChats{0};
};

struct PollResult {
    QVector<DirtyMark> marks;
    int waitingChats{0};
};

PollResult pollChanges(AccountState& state, const QString& directory, const QString& dbPath, const QSet<QString>& hidden);
RunResult runBackup(const Vault& vault, AccountState& state, const RunInput& input);
Status deleteMachine(const Vault& vault, AccountState& state, const QString& directory);

}
