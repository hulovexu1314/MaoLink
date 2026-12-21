#pragma once
#include "core_backend.hpp"
#include "core_download.hpp"
#include <QByteArray>
#include <QString>

namespace ml {
inline constexpr auto bundledCoreVersion = MihomoBackend::version;
struct CoreImage {
    QString tag;
    QString file;
    QByteArray digest;
    Backend backend = Backend::Mihomo;
    static CoreImage concord() { return {{}, {}, {}, Backend::Concord}; }
    bool isConcord() const { return backend == Backend::Concord; }
    bool bundled() const { return file.isEmpty(); }
    QString version() const {
        return isConcord() ? QString::fromLatin1(ConcordBackend::version)
                           : bundled() ? QString::fromLatin1(bundledCoreVersion) : tag;
    }
    QString label() const { return (isConcord() ? "Concord " : "Mihomo ") + version(); }
};
namespace core {
CoreImage load(const QString& directory);
CoreImage update(const QString& directory, const CoreImage& installed, download::Progress& progress);
void reset(const QString& directory);
} // namespace core
} // namespace ml
