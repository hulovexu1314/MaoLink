#include "account_provider.hpp"

namespace ml {
namespace {
class Maomaoyun final : public IAccountProvider {
  public:
    std::string_view id() const noexcept override { return "maomaoyun"; }
    std::wstring_view name() const noexcept override { return L"猫猫云"; }
    AccountCapabilities capabilities() const noexcept override {
        return {.login = true,
                .discovery = true,
                .registration = true,
                .recovery = true,
                .sync = true,
                .devices = true,
                .services = true};
    }

    std::wstring discover(const account::Transport& transport) const override {
        return account::discover(transport);
    }
    account::Result login(const std::wstring& base, const std::wstring& email, const std::wstring& password,
                          const account::Transport& transport) const override {
        return account::login(base, email, password, transport);
    }
    account::Result sync(const std::wstring& base, const std::string& token,
                         const account::Transport& transport) const override {
        return account::sync(base, token, transport);
    }
    mx::Json service(const std::wstring& base, const std::string& token, const std::string& op,
                     const mx::Json& params, const account::Transport& transport) const override {
        return account::service(base, token, op, params, transport);
    }
};
} // namespace

const IAccountProvider& maomaoyun() noexcept {
    static const Maomaoyun provider;
    return provider;
}

std::span<const IAccountProvider* const> accountProviders() noexcept {
    static const IAccountProvider* const builtins[] = {&maomaoyun()};
    return builtins;
}

const IAccountProvider* accountProvider(std::string_view id) noexcept {
    if (!id.empty()) {
        for (const auto* provider : accountProviders())
            if (provider->id() == id)
                return provider;
    }
    return nullptr;
}

AccountCapabilities accountCapabilities(std::string_view id) noexcept {
    if (const auto* provider = accountProvider(id))
        return provider->capabilities();
    return {};
}

namespace maomaoyunProtocol {
namespace {
// Request identifiers, argument order, and method are part of the 5.6.3 service contract.
// Keep public discovery sources separate from authenticated API requests.
constexpr Route routes[] = {
    {"profile", "profile", true, "token", "time"},
    {"deviceList", "device/list", true, "token", ""},
    {"deviceHistory", "device/history", true, "token id", ""},
    {"deviceKick", "device/kick", true, "token id", ""},
    {"storeRedirect", "getTempToken", true, "token", ""},
    {"discovery", "config", false, "", "time"},
    {"login", "applogin", true, "email password v", "time"},
    {"sync", "appsync", true, "token v", "time"},
    {"config", "config", false, "", "token"},
    {"verify", "appsendEmailVerify", true, "email", ""},
    {"register", "appregister", true, "email password email_code invite_code", ""},
    {"forget", "appforget", true, "email email_code password", ""},
    {"plans", "appshop", false, "", ""},
    {"payments", "apppaymentmethod", false, "", ""},
    {"notice", "appnotice", false, "", "_time"},
    {"version", "appupdate", true, "system version", ""},
    {"alert", "appalert", true, "token lang", ""},
    {"orders", "orderfetch", false, "", "token"},
    {"detail", "orderdetail", true, "", "token trade_no"},
    {"coupon", "couponCheck", true, "code plan_id token", "time"},
    {"save", "ordersave", true, "period plan_id token coupon_code", "time"},
    {"checkout", "checkout", true, "trade_no method token usertoken", "time"},
    {"payStatus", "checktrade", true, "trade_no token", ""},
    {"cancel", "ordercancel", true, "trade_no token", ""},
    {"invites", "appinvite", true, "token", ""},
    {"newInvite", "inviteCodeNew", true, "token", ""},
    {"inviteList", "invitedetails", true, "token", ""},
    {"transfer", "transfer", true, "token transfer_amount", ""},
    {"withdraw", "withdraw", true, "token withdraw_account withdraw_method", ""},
};
constexpr const wchar_t* providers[] = {L"https://maomaoyunapp.oss-cn-beijing.aliyuncs.com/android.txt",
                                        L"https://maomaoyunapp1.oss-cn-beijing.aliyuncs.com/android.txt",
                                        L"https://api.maomaooss.com/android.txt"};
constexpr Protocol protocol{"5.6.3", L"api/v1/app/", L"X-Profile-Version: 2\r\n", routes, providers};
} // namespace
const Protocol& spec() noexcept {
    return protocol;
}
} // namespace maomaoyunProtocol
} // namespace ml
