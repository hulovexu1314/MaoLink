#pragma once

#include <QPixmap>
#include <QString>

namespace ui {
// Presentation only. Always use the original node string for routing and selection.
QPixmap nodeFlag(const QString& name);
QString nodeDisplayName(const QString& name);
} // namespace ui
