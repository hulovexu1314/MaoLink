#pragma once
#include <QString>

class QWidget;
class QPushButton;

namespace ui {
void loadPreferences(bool persist);
QWidget* preferenceControls();
QPushButton* titleHelp(const QString& title);
QString accentHex();
QString caption(const QString& source);
void bindCaption(QWidget* widget);
} // namespace ui
