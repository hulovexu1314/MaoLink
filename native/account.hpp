#pragma once
#include "export.hpp"
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace account {
// Requests are in-memory only. Never write their URL, headers or body to logs.
struct Request {
    std::wstring url, headers, method = L"GET";
    std::string body;
};
struct Response {
    std::string body;
    std::wstring subscriptionUserinfo;
    Response(std::string payload, std::wstring header = {})
        : body(std::move(payload)), subscriptionUserinfo(std::move(header)) {}
    Response(const char* text) : body(text) {}
};
using Transport = std::function<Response(const Request&)>;

struct Result {
    std::string token;
    std::wstring plan, expire, used, left, issue;
    // 5.6.3 exposes server-formatted quantities and the percentage *remaining*.
    std::wstring quotaUsed, quotaTotal, quotaRemainingPercent;
    std::wstring resetAt, resetDays;
    std::int64_t usageAt = 0;
    // Parsed counters only, for a manually added HTTPS subscription.
    mx::Json subscriptionUsage = mx::Json::object();
    int preview = 0, skipped = 0;
    mx::Outputs files;
    std::vector<std::string> previewNames;
    mx::Json routing = mx::Json::object();
    mx::Json nodeDns = mx::Json::object();
    // Data-only snapshot of the matched subscription. Never pass it to Mihomo or the exporter.
    mx::Json original = mx::Json::object();
    std::string source;
    bool syncFailed = false, profileFailed = false, subscriptionFailed = false;
    std::string mainGroup;
    std::int64_t profileGen = 0;
    bool hasProfile = false;
    // An incomplete response is not an instruction to remove the last good profile.
    bool clearedProfile = false;
};

std::wstring discover(const Transport& transport = {});
Result login(const std::wstring& base, const std::wstring& email, const std::wstring& password,
             const Transport& transport = {});
Result usage(const std::wstring& base, const std::string& token, const Transport& transport = {});
Result sync(const std::wstring& base, const std::string& token, const Transport& transport = {});

// Operation IDs and parameter names follow docs/api-diff-5.6.3.json.
// Returns the entire response envelope. Pass only the required public fields on to the UI.
mx::Json service(const std::wstring& base, const std::string& token, const std::string& op,
                 const mx::Json& params = {}, const Transport& transport = {});
// Accept the service's nested, top-level and scalar order-number response formats.
std::string createdOrderNumber(const mx::Json& reply);

Result importText(const std::string& utf8);
// Recreate the runtime projection only for the exact same saved nodes.
void recoverRouting(Result& result);
Result importFile(const std::wstring& path);
Result subscribe(const std::wstring& httpsUrl, const Transport& transport = {});
// 0 = Mihomo, 1 = URI lines, 2 = Base64, 3 = sing-box. Refuses to overwrite existing files.
void save(const mx::Outputs& files, int which, const std::wstring& path);
} // namespace account
