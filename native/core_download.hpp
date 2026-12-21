#pragma once

#include <QByteArray>
#include <QString>
#include <atomic>

namespace ml::download {
struct Release {
    QString version;
    QString url;
    QByteArray sha256; // GitHub's ZIP digest, 64 lowercase hex characters.
    qint64 size = 0;
};

// Run the blocking calls on a worker. Errors are sanitized std::runtime_error messages.
struct Progress {
    std::atomic_bool cancelled{false};
    std::atomic_int percent{-1};
    void checkpoint() const;
};
Release latest(Progress* progress = nullptr);
QByteArray fetch(const Release& release, Progress* progress = nullptr);
bool newer(const QString& candidate, const QString& installed);

// Pure validation routines, also used by the offline checks.
namespace detail {
Release parseRelease(const QByteArray& body);
QString assetPath(const QString& location);
QByteArray unpack(const Release& release, const QByteArray& zip);
} // namespace detail
} // namespace ml::download
