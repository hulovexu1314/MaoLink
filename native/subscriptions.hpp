#pragma once
#include "account.hpp"
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QUuid>

namespace ml {
// Login credentials and account quotas are never part of a manual subscription.
// Inactive documents are compressed once. The active one lives in the legacy
// top-level fields so there is only one copy of each document on disk.
struct Subscription {
    QString name, url, file, group, choice;
    QString libraryId = QUuid::createUuid().toString(QUuid::Id128);
    QStringList mergedFrom;
    bool snapshot = false;
    QByteArray archive;
    qint64 updated = 0, attempted = 0;
    int count = 0, hours = 0;
    bool failed = false, simple = false, automatic = false, pinned = false;
    bool selectionExpired = false;
    mx::Json usage = mx::Json::object();
    QString usageSummary() const;
    bool usageWarning() const;
    void capture(const account::Result& data, bool accountSettings = false);
    account::Result open(bool accountSettings = false) const;
    bool due(qint64 now) const;
    mx::Json state(bool active) const;
    static Subscription read(const mx::Json& item);
};
} // namespace ml
