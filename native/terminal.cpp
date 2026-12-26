#include "terminal.hpp"
#include "preferences.hpp"
#include "widgets.hpp"
#include <windows.h>
#include <shlobj.h>

namespace ui {
namespace {
bool valid(int port, int shell) {
    return port >= 1024 && port <= 65535 && shell >= 0 && shell <= 2;
}

QString address(int port) {
    // MaoLink's mixed port accepts HTTP CONNECT for HTTPS targets.
    return QString("http://127.0.0.1:%1").arg(port);
}

QString systemDirectory() {
    wchar_t path[MAX_PATH];
    const auto size = GetSystemDirectoryW(path, MAX_PATH);
    return size && size < MAX_PATH ? QString::fromWCharArray(path, size) : QString{};
}

QString folder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    const auto hr = SHGetKnownFolderPath(id, 0, nullptr, &path);
    const auto result = SUCCEEDED(hr) ? QString::fromWCharArray(path) : QString{};
    CoTaskMemFree(path);
    return result;
}

QString executable(int shell) {
    // No search through PATH, the application's directory, or shell aliases.
    if (shell == 2) {
        for (const auto* id : {&FOLDERID_ProgramFiles, &FOLDERID_ProgramFilesX86}) {
            const auto base = folder(*id);
            if (base.isEmpty())
                continue;
            const auto path = base + "\\Git\\bin\\bash.exe";
            if (QFileInfo(path).isFile())
                return path;
        }
        return {};
    }
    const auto base = systemDirectory();
    if (base.isEmpty())
        return {};
    return base + (shell == 0 ? "\\WindowsPowerShell\\v1.0\\powershell.exe" : "\\cmd.exe");
}
} // namespace

namespace terminal {
QString command(int port, int shell, bool enable) {
    if (!valid(port, shell))
        return {};
    const auto url = address(port);
    if (shell == 0)
        return enable ? QString("$env:HTTP_PROXY='%1'; $env:HTTPS_PROXY='%1'").arg(url)
                      : QString("$env:HTTP_PROXY=$null; $env:HTTPS_PROXY=$null");
    if (shell == 1)
        return enable ? QString("set \"HTTP_PROXY=%1\" && set \"HTTPS_PROXY=%1\"").arg(url)
                      : QString("set \"HTTP_PROXY=\" & set \"HTTPS_PROXY=\"");
    return enable ? QString("export http_proxy='%1' https_proxy='%1' HTTP_PROXY='%1' HTTPS_PROXY='%1'").arg(url)
                  : QString("unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY");
}

QProcessEnvironment environment(QProcessEnvironment base, int port, int shell) {
    if (!valid(port, shell))
        return base;
    // Windows variable names are case insensitive, but MSYS uses the original
    // casing. Use lower-case names for POSIX clients such as curl under Bash.
    for (auto name : {QString("HTTP_PROXY"), QString("HTTPS_PROXY")}) {
        base.remove(name);
        base.remove(name.toLower());
        base.insert(shell == 2 ? name.toLower() : name, address(port));
    }
    return base;
}
} // namespace terminal

QString openTerminal(int port, int shell) {
    if (!valid(port, shell))
        return "终端类型或本地代理端口无效";
    const auto program = executable(shell);
    if (program.isEmpty() || !QFileInfo(program).isFile())
        return shell == 2 ? "未在 Program Files 找到 Git Bash，请复制命令到已有 Bash 终端。"
                          : "找不到所选的 Windows 终端，请改用复制命令。";
    const auto path = program.toStdWString();
    const auto home = folder(FOLDERID_Profile).toStdWString();
    if (home.empty())
        return "无法获取当前用户的主目录";
    // No user data on the command line. Only this new, interactive console
    // receives the proxy. Existing shells and the system environment are untouched.
    const wchar_t* flags[] = {L" -NoLogo -NoProfile", L" /D", L" --noprofile --norc -i"};
    auto commandLine = L"\"" + path + L"\"" + flags[shell];
    auto vars = terminal::environment(QProcessEnvironment::systemEnvironment(), port, shell).toStringList();
    vars.sort(Qt::CaseInsensitive);
    auto block = vars.join(QChar(0)).toStdWString();
    block.push_back(L'\0'); // std::wstring supplies the second, final NUL.
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_SHOWNORMAL;
    PROCESS_INFORMATION process{};
    const BOOL success = CreateProcessW(path.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                                        CREATE_NEW_CONSOLE | CREATE_UNICODE_ENVIRONMENT, block.data(),
                                        home.c_str(), &startup, &process);
    SecureZeroMemory(block.data(), block.size() * sizeof(wchar_t));
    if (!success)
        return "无法打开所选终端，可复制命令并在已有终端中执行。";
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return {};
}

QWidget* terminalControls(int port, bool enabled, int shell, std::function<bool()> ready,
                          std::function<void(bool, int)> changed,
                          std::function<void(int)> open, std::function<void(QString)> notify) {
    auto* panel = new QWidget;
    panel->setObjectName("terminalControls");
    auto* layout = row(panel, 7);
    layout->addWidget(titleBlock("Laptop", "终端代理", "开启后在概览显示地址"), 1);
    auto* toggle = button("", {}, "subtle", {}, "terminalToggle");
    toggle->setCheckable(true);
    toggle->setChecked(enabled);
    toggle->setAccessibleName("终端代理");
    layout->addWidget(toggle);
    auto* list = new QComboBox;
    list->setObjectName("terminalShell");
    list->setAccessibleName("终端类型");
    list->setFixedWidth(132);
    list->addItems({"PowerShell", "CMD", "Bash"});
    list->setCurrentIndex(shell >= 0 && shell < list->count() ? shell : 0);
    layout->addWidget(list);
    auto* copy = button(
        "",
        [=] {
            const bool use = toggle->isChecked();
            if (use && !ready()) {
                notify(caption("请先建立受保护的连接，再使用终端代理"));
                return;
            }
            const auto text = terminal::command(port, list->currentIndex(), use);
            if (text.isEmpty()) {
                notify("本地代理端口无效，请检查端口设置");
                return;
            }
            QApplication::clipboard()->setText(text);
            notify(use ? "已复制，请先启动内核，再在目标终端执行命令。"
                       : "已复制清除命令，在目标终端执行后移除该会话的 HTTP 和 HTTPS 代理。");
        },
        "subtle", "Copy", "copyTerminal");
    layout->addWidget(copy);
    auto* launch = button(
        "",
        [=] {
            if (toggle->isChecked())
                open(list->currentIndex());
        },
        "primary", "ExternalLink", "openTerminal");
    launch->setFixedWidth(42);
    launch->setAccessibleName("打开终端");
    layout->addWidget(launch);
    auto refresh = [=] {
        const bool use = toggle->isChecked();
        toggle->setText(use ? "已开启" : "已关闭");
        bindCaption(toggle);
        toggle->setToolTip(use ? "关闭后可复制清除命令，已打开的终端保持原设置" : "开启后可打开带代理的新终端");
        toggle->setProperty("role", use ? "primary" : "subtle");
        toggle->style()->unpolish(toggle);
        toggle->style()->polish(toggle);
        copy->setText(use ? "复制命令" : "复制清除命令");
        bindCaption(copy);
        const auto hint = caption("请先建立受保护的连接，再使用终端代理");
        copy->setToolTip(use && !ready() ? hint : terminal::command(port, list->currentIndex(), use));
        launch->setVisible(use);
        launch->setEnabled(use);
        launch->setToolTip(!ready() ? hint : "打开带代理的新 " + (list->currentIndex() == 2 ? "Git Bash" : list->currentText()));
    };
    refresh();
    auto update = [=] {
        refresh();
        changed(toggle->isChecked(), list->currentIndex());
    };
    QObject::connect(toggle, &QPushButton::toggled, panel, update);
    QObject::connect(list, &QComboBox::currentIndexChanged, panel, update);
    return panel;
}
} // namespace ui
