#pragma once
#include "core_backend.hpp"
#include "core_download.hpp"
#include <QByteArray>
#include <QString>

namespace ml {
inline constexpr auto bundledCoreVersion = CoreBackend::version;
struct CoreImage {
    QString tag;
    QString file;
    QByteArray digest;
    bool bundled() const { return file.isEmpty(); }
    QString version() const { return bundled() ? QString::fromLatin1(bundledCoreVersion) : tag; }
};
namespace core {
CoreImage load(const QString& directory);
CoreImage update(const QString& directory, const CoreImage& installed, download::Progress& progress);
void reset(const QString& directory);
} // namespace core
} // namespace ml
