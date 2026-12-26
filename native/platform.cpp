#include "platform.hpp"
#include <windows.h>
#include <wininet.h>
#include <wincrypt.h>
#include <QDir>
#include <QStandardPaths>
#include <QSaveFile>
#include <optional>
#include <QRegularExpression>
#include <QSet>
#include <QMap>

namespace local {
// A profile can contain the original subscription, normalized YAML and the
// routing overlay. Never replace an existing file with a blob we cannot read.
constexpr auto maxStoredBytes = 64u * 1024 * 1024;

QString dataDir() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty() || !QDir().mkpath(dir))
        throw std::runtime_error("无法创建本机数据目录");
    return dir;
}

struct Buffer {
    DATA_BLOB blob{};
    ~Buffer() {
        if (blob.pbData) {
            SecureZeroMemory(blob.pbData, blob.cbData);
            LocalFree(blob.pbData);
        }
    }
};
void write(const QString& path, const Json& data) {
    auto raw = data.dump();
    if (raw.size() > maxStoredBytes) {
        SecureZeroMemory(raw.data(), raw.size());
        throw std::runtime_error("本机配置过大，已保留上次保存的数据");
    }
    DATA_BLOB src{DWORD(raw.size()), reinterpret_cast<BYTE*>(raw.data())};
    Buffer dst;
    const BOOL ok =
        CryptProtectData(&src, L"MaoLink", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst.blob);
    SecureZeroMemory(raw.data(), raw.size());
    QSaveFile file(path);
    if (!ok || dst.blob.cbData > maxStoredBytes || !file.open(QIODevice::WriteOnly) ||
        file.write(reinterpret_cast<const char*>(dst.blob.pbData), dst.blob.cbData) != dst.blob.cbData ||
        !file.commit())
        throw std::runtime_error("无法安全保存本机数据，请检查目录权限");
}
Json read(const QString& path, bool* missing) {
    if (missing)
        *missing = false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        // QFile::exists() also returns false for access errors. Only a confirmed
        // missing file in the profile directory authorizes a first-run save.
        const auto nativePath = QDir::toNativeSeparators(path).toStdWString();
        if (GetFileAttributesW(nativePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            const auto error = GetLastError();
            if (error == ERROR_FILE_NOT_FOUND || (!missing && error == ERROR_PATH_NOT_FOUND)) {
                if (missing)
                    *missing = true;
                return Json::object();
            }
        }
        throw std::runtime_error("本机数据无法读取");
    }
    const auto size = file.size();
    if (size <= 0 || size > maxStoredBytes)
        throw std::runtime_error("本机数据为空或过大");
    auto raw = file.read(size + 1);
    if (file.error() != QFileDevice::NoError || raw.size() != size)
        throw std::runtime_error("本机数据无法读取");
    DATA_BLOB src{DWORD(raw.size()), reinterpret_cast<BYTE*>(raw.data())};
    Buffer dst;
    if (!CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &dst.blob))
        throw std::runtime_error("无法读取会话，请使用保存数据的 Windows 用户");
    return Json::parse(dst.blob.pbData, dst.blob.pbData + dst.blob.cbData);
}

namespace {
using Proxy = ProxySnapshot;
std::optional<Proxy> lastRestored, loginBaseline;
Proxy accessProxy(const Proxy* change = nullptr) {
    INTERNET_PER_CONN_OPTIONW opts[2]{};
    opts[0].dwOption = change ? INTERNET_PER_CONN_FLAGS : INTERNET_PER_CONN_FLAGS_UI;
    opts[1].dwOption = INTERNET_PER_CONN_PROXY_SERVER;
    INTERNET_PER_CONN_OPTION_LISTW list{sizeof(list), nullptr, 2, 0, opts};
    DWORD bytes = sizeof(list);
    if (change) {
        opts[0].Value.dwValue = change->flags;
        opts[1].Value.pszValue = const_cast<wchar_t*>(change->server.c_str());
        if (!InternetSetOptionW(nullptr, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, bytes))
            throw std::runtime_error("Windows 拒绝更改系统代理，请检查策略");
        InternetSetOptionW(nullptr, INTERNET_OPTION_SETTINGS_CHANGED, nullptr, 0);
        InternetSetOptionW(nullptr, INTERNET_OPTION_REFRESH, nullptr, 0);
        return *change;
    }
    if (!InternetQueryOptionW(nullptr, INTERNET_OPTION_PER_CONNECTION_OPTION, &list, &bytes))
        throw std::runtime_error("无法读取 Windows 系统代理");
    auto server = opts[1].Value.pszValue;
    Proxy result{opts[0].Value.dwValue, server ? server : L""};
    if (server)
        GlobalFree(server);
    return result;
}
QString recoveryPath() {
    return dataDir() + "/system-proxy.dpapi";
}
} // namespace
bool systemProxyMatches(int port) {
    return accessProxy() == Proxy{PROXY_TYPE_DIRECT | PROXY_TYPE_PROXY, L"127.0.0.1:" + std::to_wstring(port)};
}
bool restoreProxy(bool prepareLogin) {
    if (prepareLogin)
        loginBaseline.reset();
    auto path = recoveryPath();
    if (!QFile::exists(path)) {
        if (prepareLogin)
            loginBaseline = accessProxy();
        return false;
    }
    lastRestored.reset();
    const auto record = read(path);
    const Proxy ours{PROXY_TYPE_DIRECT | PROXY_TYPE_PROXY,
                     QString::fromStdString(record.at("target")).toStdWString()};
    if (accessProxy() == ours) {
        const Proxy saved{record.at("flags").get<DWORD>(),
                          QString::fromStdString(record.at("previous")).toStdWString()};
        accessProxy(&saved);
        if (accessProxy() != saved)
            throw std::runtime_error("未能恢复原代理，请检查 Windows 的代理设置");
        lastRestored = saved;
    }
    // Respect edits made by another application while MaoLink was running.
    if (!QFile::remove(path))
        throw std::runtime_error("系统代理记录清理失败");
    if (prepareLogin)
        loginBaseline = lastRestored;
    return lastRestored.has_value();
}
void validateProxyStart(ProxyStart start, const ProxySnapshot& current, const std::optional<ProxySnapshot>& baseline) {
    if (start == ProxyStart::Login && (!baseline || *baseline != current ||
                                       (current.flags & (PROXY_TYPE_PROXY | PROXY_TYPE_AUTO_PROXY_URL))))
        throw ProxyConflict("系统代理已被占用或发生变化，已取消开机自动连接");
    if (start == ProxyStart::Recovery && (!baseline || *baseline != current))
        throw ProxyConflict("系统代理已变化，已取消自动重连");
}
static Proxy checkedProxy(ProxyStart start) {
    // Startup has already restored our own record. Never let a later record
    // silently replace the baseline used for an automatic connection.
    if (start != ProxyStart::Manual && QFile::exists(recoveryPath()))
        throw ProxyConflict("系统代理恢复记录已变化，已取消自动连接");
    auto current = accessProxy();
    validateProxyStart(start, current, start == ProxyStart::Login ? loginBaseline : lastRestored);
    return current;
}
void preflightProxy(ProxyStart start) {
    (void)checkedProxy(start);
}
ProxySnapshot prepareProxy(int port, ProxyStart start) {
    if (port < 1024 || port > 65535)
        throw std::runtime_error("请检查本地端口");
    if (start == ProxyStart::Manual)
        restoreProxy();
    const auto path = recoveryPath();
    const auto saved = checkedProxy(start);
    const Proxy target{PROXY_TYPE_DIRECT | PROXY_TYPE_PROXY, L"127.0.0.1:" + std::to_wstring(port)};
    write(path, {{"flags", saved.flags},
                 {"previous", QString::fromStdWString(saved.server).toStdString()},
                 {"target", QString::fromStdWString(target.server).toStdString()}});
    if (accessProxy() != saved) {
        QFile::remove(path);
        throw ProxyConflict("其他程序已更改代理，请核对后重试");
    }
    return target;
}
void enableProxy(const ProxySnapshot& target) {
    try {
        accessProxy(&target);
        if (accessProxy() != target)
            throw std::runtime_error("无法启用系统代理");
    } catch (...) {
        restoreProxy();
        throw;
    }
}

static QString fold(const QString& s) {
    return s.normalized(QString::NormalizationForm_KC).toCaseFolded();
}
QStringList keywords(const QString& input) {
    QStringList out;
    QSet<QString> seen;
    for (const auto& part : input.split(QRegularExpression("[,，;；、\\r\\n\\x{2028}\\x{2029}]"))) {
        QString word = part.trimmed(), key = fold(word);
        if (key.isEmpty() || seen.contains(key))
            continue;
        if (word.size() > 240 || word.toUcs4().size() > 120 || out.size() >= 100 ||
            word.contains(QRegularExpression("[\\x00-\\x1f\\x7f]")))
            throw std::runtime_error("最多 100 个关键词，每个词限 120 字");
        seen.insert(key);
        out.push_back(word);
    }
    return out;
}
bool excluded(const QStringList& terms, const QString& name) {
    static const QRegularExpression region(
        R"(^(?:(?:中国|中國)?香港(?:特[别別]行政[区區])?|港[区區服岛島线線]|🇭🇰️?|hk(?:g|sar)?|h\.k\.?|hong[\s._-]*kong(?:[\s._-]*sar)?)$)");
    static const QRegularExpression match(
        R"(香港|港[区區服岛島线線]|🇭🇰|hong[\s._-]*kong|(?:^|[^a-z])(?:hk(?:g|sar)?|h\.k)(?![a-z]))");
    auto n = fold(name);
    for (const auto& term : terms) {
        auto k = fold(term);
        if (region.match(k).hasMatch() ? match.match(n).hasMatch() : n.contains(k))
            return true;
    }
    return false;
}
QString best(const QStringList& names, const QMap<QString, int>& delays, const QString& current) {
    QString winner;
    for (const auto& n : names)
        if (delays.value(n) > 0 && (winner.isEmpty() || delays[n] < delays[winner]))
            winner = n;
    if (!winner.isEmpty() && names.contains(current) && delays.value(current) > 0 &&
        delays[current] <= delays[winner] + 30)
        return current;
    return winner;
}
} // namespace local
