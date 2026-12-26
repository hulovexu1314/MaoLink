#pragma once
#include <nlohmann/json.hpp>
#include <QStringList>
#include <QMap>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
namespace local {
using Json = nlohmann::json;
QString dataDir();
void write(const QString& path, const Json& data);
Json read(const QString& path, bool* missing = nullptr);
enum class ProxyStart { Manual, Recovery, Login };
struct ProxySnapshot {
    std::uint32_t flags{};
    std::wstring server;
    bool operator==(const ProxySnapshot&) const = default;
};
struct ProxyConflict : std::runtime_error {
    using std::runtime_error::runtime_error;
};
void validateProxyStart(ProxyStart start, const ProxySnapshot& current,
                        const std::optional<ProxySnapshot>& baseline);
void preflightProxy(ProxyStart start);
ProxySnapshot prepareProxy(int port, ProxyStart start);
void enableProxy(const ProxySnapshot& target);
// A failure while checking ownership or committing the recovery file is
// unambiguously before the takeover. A failed WinINet write can be partial.
template <class Prepare, class Commit, class Cancel>
void takeOverProxy(ProxyStart start, bool freshGuard, Prepare prepare, Commit commit, Cancel cancel) {
    ProxySnapshot target;
    try {
        target = prepare();
    } catch (...) {
        if (freshGuard && start != ProxyStart::Manual)
            cancel();
        throw;
    }
    commit(target);
}
bool restoreProxy(bool prepareLogin = false);
bool systemProxyMatches(int port);
QStringList keywords(const QString& input);
bool excluded(const QStringList& terms, const QString& name);
QString best(const QStringList& names, const QMap<QString, int>& delays, const QString& current);
} // namespace local
