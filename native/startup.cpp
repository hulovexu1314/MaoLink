#include "startup.hpp"
#include <QCoreApplication>
#include <QDir>
#include <windows.h>
#include <stdexcept>

namespace ml::startup {
namespace {
constexpr wchar_t run[] = LR"(Software\Microsoft\Windows\CurrentVersion\Run)";
constexpr wchar_t approval[] = LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run)";
constexpr wchar_t policy[] = LR"(Software\Microsoft\Windows\CurrentVersion\Policies\Explorer)";
constexpr wchar_t name[] = L"MaoLink";
constexpr int maxCommand = 260;

bool missing(LSTATUS result) {
    return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND;
}

bool disabledByPolicy(HKEY hive) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    auto result = RegGetValueW(hive, policy, L"DisableCurrentUserRun", RRF_RT_REG_DWORD, nullptr, &value, &size);
    if (missing(result))
        return false;
    if (result != ERROR_SUCCESS || size != sizeof(value))
        throw std::runtime_error("无法检查 Windows 登录启动策略");
    return value != 0;
}

class Registry final : public detail::Store {
  public:
    detail::Entry read() const override {
        detail::Entry entry;
        wchar_t text[maxCommand + 1]{};
        DWORD size = sizeof(text);
        auto result =
            RegGetValueW(HKEY_CURRENT_USER, run, name, RRF_RT_REG_SZ | RRF_NOEXPAND, nullptr, text, &size);
        if (result == ERROR_SUCCESS) {
            if (!size || size % sizeof(wchar_t) != 0)
                throw std::runtime_error("启动项格式异常，已保留原值");
            entry.command = QString::fromWCharArray(text, static_cast<qsizetype>(size / sizeof(wchar_t) - 1));
        } else if (!missing(result)) {
            if (result == ERROR_MORE_DATA || result == ERROR_UNSUPPORTED_TYPE)
                throw std::runtime_error("已有同名启动项，格式不匹配，已保留原值");
            throw std::runtime_error("无法读取当前用户的开机启动项");
        }
        entry.policyDisabled = disabledByPolicy(HKEY_CURRENT_USER) || disabledByPolicy(HKEY_LOCAL_MACHINE);
        // Explorer's approval record is implementation-specific. Read only its known layout.
        // Unknown values are not evidence of permission to start the program.
        DWORD record[3]{};
        size = sizeof(record);
        result = RegGetValueW(HKEY_CURRENT_USER, approval, name, RRF_RT_REG_BINARY, nullptr, record, &size);
        if (!missing(result)) {
            if (result != ERROR_SUCCESS || size != sizeof(record))
                throw std::runtime_error("无法确认启动状态，请在 Windows 启动应用中检查");
            entry.approval = record[0];
        }
        return entry;
    }
    void write(const std::optional<QString>& command) override {
        LSTATUS result;
        if (command) {
            const auto data = command->toStdWString();
            result = RegSetKeyValueW(HKEY_CURRENT_USER, run, name, REG_SZ, data.c_str(),
                                     static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
        } else {
            result = RegDeleteKeyValueW(HKEY_CURRENT_USER, run, name);
        }
        if (result != ERROR_SUCCESS)
            throw std::runtime_error("无法修改当前用户的开机启动项，请检查 Windows 权限");
    }
};

struct Command {
    QString path;
    bool silent = false;
};

const QString suffix = " " + QString::fromLatin1(autostartArgument);

Command parseCommand(QString value) {
    // Only accept one executable and our exact sign-in flag. Older releases omitted the flag.
    if (value.contains(QChar::Null) || value.contains('\r') || value.contains('\n'))
        return {};
    const bool silent = value.endsWith(suffix);
    if (silent)
        value.chop(suffix.size());
    if (value.size() >= 2 && value.startsWith('"') && value.endsWith('"'))
        value = value.mid(1, value.size() - 2);
    else if (value.contains(' ') || value.contains('\t'))
        return {};
    if (value.contains('"'))
        return {};
    value = QDir::fromNativeSeparators(value);
    const bool absolute =
        value.startsWith("//") || (value.size() >= 3 && value[0].isLetter() && value.mid(1, 2) == ":/");
    if (!absolute || !value.endsWith("/MaoLink.exe", Qt::CaseInsensitive))
        return {};
    return {QDir::cleanPath(value), silent};
}

Status evaluate(const detail::Entry& entry, const QString& executable) {
    Status s;
    if (entry.command) {
        const auto command = parseCommand(*entry.command);
        if (command.path.isEmpty()) {
            s.detail = "同名启动项指向其他命令，已保留原值";
            return s;
        }
        s.registered = true;
        const auto current = QDir::cleanPath(QDir::fromNativeSeparators(executable));
        s.oldPath = !command.silent || command.path.compare(current, Qt::CaseInsensitive) != 0;
    }
    const auto approvalCode = entry.approval.value_or(2);
    s.blocked = entry.policyDisabled || (approvalCode != 2 && approvalCode != 6);
    s.enabled = s.registered && !s.oldPath && !s.blocked;
    s.canChange = !s.blocked || s.registered;
    if (entry.policyDisabled)
        s.detail = "Windows 策略已限制登录启动";
    else if (approvalCode == 3 || approvalCode == 7)
        s.detail = "Windows 已禁用，请在「启动应用」中开启";
    else if (s.blocked)
        s.detail = "启动状态未知，请在 Windows 启动应用中检查";
    else if (s.oldPath)
        s.detail = "检测到旧启动项，可切换为当前版本并静默启动到托盘";
    else
        s.detail = "登录 Windows 后静默启动到托盘";
    return s;
}
} // namespace

Status detail::inspect(const Store& store, const QString& executable) {
    try {
        return evaluate(store.read(), executable);
    } catch (const std::exception& error) {
        Status unavailable;
        unavailable.detail = QString::fromUtf8(error.what());
        return unavailable;
    }
}

Status detail::setEnabled(Store& store, const QString& executable, bool enable, bool replaceOld) {
    const auto previous = store.read();
    const auto current = evaluate(previous, executable);
    if (!current.canChange || (enable && current.blocked))
        throw std::runtime_error(current.detail.toStdString());
    if (current.oldPath && !replaceOld)
        throw std::runtime_error("检测到旧启动项，请确认后再修改");
    if ((enable && current.enabled) || (!enable && !current.registered))
        return current;
    std::optional<QString> next;
    if (enable) {
        next = '"' + QDir::toNativeSeparators(executable) + '"' + suffix;
        if (next->size() > maxCommand || parseCommand(*next).path.isEmpty())
            throw std::runtime_error("程序路径过长或无效，请检查 MaoLink.exe 的位置");
    }
    if (store.read() != previous)
        throw std::runtime_error("启动项已变化，请刷新后再试");
    store.write(next);
    const auto saved = store.read();
    if (saved.command != next)
        throw std::runtime_error("启动项未通过写入校验，请检查 Windows 启动应用");
    const auto result = evaluate(saved, executable);
    if (enable && !result.enabled)
        throw std::runtime_error(result.detail.toStdString());
    return result;
}

Status inspect() {
    return detail::inspect(Registry{}, QCoreApplication::applicationFilePath());
}
Status setEnabled(bool enable, bool replaceOld) {
    Registry store;
    return detail::setEnabled(store, QCoreApplication::applicationFilePath(), enable, replaceOld);
}
} // namespace ml::startup
