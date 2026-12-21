#pragma once
#include "core_download.hpp"
#include <QByteArray>
#include <QString>

namespace ml {
inline constexpr auto bundledCoreVersion = "v1.19.35";
inline constexpr auto singBoxVersion = "sing-box 1.14.10";
inline constexpr auto singBoxDigest = "60b7336156e510111d69ebe58a82d3cef4f96450ee1c4aa65927bd2c4bf4f663";
struct CoreImage {
    QString tag;
    QString file;
    QByteArray digest;
    bool bundled() const { return file.isEmpty(); }
    bool singBox() const { return bundled() && tag == singBoxVersion; }
    QString version() const { return bundled() && !singBox() ? QString::fromLatin1(bundledCoreVersion) : tag; }
};
namespace core {
CoreImage load(const QString& directory);
CoreImage update(const QString& directory, const CoreImage& installed, download::Progress& progress);
void reset(const QString& directory);
} // namespace core
} // namespace ml
