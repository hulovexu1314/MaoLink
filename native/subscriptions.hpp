#pragma once
#include "account.hpp"
#include <QByteArray>
#include <QList>
#include <QString>

namespace ml {
// Account credentials and quota are never part of a manual subscription.
// Inactive documents are compressed once. The active one lives in the legacy
// top-level fields so there is only one copy of each document on disk.
struct Subscription {
    QString name, url, file, group, choice;
    QByteArray archive;
    qint64 updated = 0, attempted = 0;
    int count = 0, hours = 0;
    bool failed = false, simple = false, automatic = false, pinned = false;
    void capture(const account::Result& data, bool accountSettings = false);
    account::Result open(bool accountSettings = false) const;
    bool due(qint64 now) const;
    mx::Json state(bool active) const;
    static Subscription read(const mx::Json& item);
};
} // namespace ml
