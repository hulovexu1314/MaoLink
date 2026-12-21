#pragma once

#include <QString>

namespace standalone {
// root is the absolute, version-specific cache directory for this build.
bool prepare(const QString& root, QString* error = nullptr);
} // namespace standalone
