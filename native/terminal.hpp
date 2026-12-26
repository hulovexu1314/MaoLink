#pragma once

#include <QProcessEnvironment>
#include <QString>
#include <functional>

class QWidget;

namespace ui {
// 0 = Windows PowerShell, 1 = Command Prompt, 2 = Git Bash.
QWidget* terminalControls(int port, bool enabled, int shell, std::function<bool()> ready,
                          std::function<void(bool, int)> changed,
                          std::function<void(int)> open, std::function<void(QString)> notify);
QString openTerminal(int port, int shell);

namespace terminal {
QString command(int port, int shell, bool enable);
QProcessEnvironment environment(QProcessEnvironment base, int port, int shell);
} // namespace terminal
} // namespace ui
