#pragma once

#include "account.hpp"
#include <span>
#include <string_view>

namespace ml {
// These are provider features. A signed-in session and the user's opt-in are separate checks.
// New providers must opt into each feature. Local subscriptions never inherit an account plugin.
struct AccountCapabilities {
    bool login = false;
    bool discovery = false;
    bool registration = false;
    bool recovery = false;
    bool sync = false;
    bool devices = false;
    bool services = false;
    bool operator==(const AccountCapabilities&) const = default;
};

class IAccountProvider {
  public:
    virtual ~IAccountProvider() = default;
    virtual std::string_view id() const noexcept = 0;
    virtual std::wstring_view name() const noexcept = 0;
    virtual AccountCapabilities capabilities() const noexcept = 0;

    // No credentials, transports, or mutable sessions live on a provider. Callers pass the
    // session explicitly so that foreground, tray, and background tasks cannot share a login.
    virtual std::wstring discover(const account::Transport& transport = {}) const = 0;
    virtual account::Result login(const std::wstring& base, const std::wstring& email,
                                  const std::wstring& password,
                                  const account::Transport& transport = {}) const = 0;
    virtual account::Result sync(const std::wstring& base, const std::string& token,
                                 const account::Transport& transport = {}) const = 0;
    virtual mx::Json service(const std::wstring& base, const std::string& token, const std::string& op,
                             const mx::Json& params = {}, const account::Transport& transport = {}) const = 0;
};

// Only implementations linked into this binary are selectable. No path, DLL name, or fallback.
const IAccountProvider& maomaoyun() noexcept;
std::span<const IAccountProvider* const> accountProviders() noexcept;
const IAccountProvider* accountProvider(std::string_view id) noexcept;
AccountCapabilities accountCapabilities(std::string_view id) noexcept;

// Private protocol data shared with the existing WinHTTP adapter in account_network.cpp.
// Another provider can supply its own request/response implementation without inheriting these routes.
namespace maomaoyunProtocol {
struct Route {
    std::string_view id, path;
    bool post;
    const char *form, *query;
};
struct Protocol {
    const char* version;
    const wchar_t* pathPrefix;
    const wchar_t* profileHeader;
    std::span<const Route> routes;
    std::span<const wchar_t* const> sources;
};
const Protocol& spec() noexcept;
} // namespace maomaoyunProtocol
} // namespace ml
