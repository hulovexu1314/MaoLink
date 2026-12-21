#include "account_detail.hpp"
#include "box_import.hpp"
#include "mm2.hpp"
#include <algorithm>
#include <chrono>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string_view>
#include <utility>

namespace account {
namespace {
using mx::Json;
using std::string;
using std::wstring;
using Fields = std::initializer_list<const char*>;
constexpr size_t maxBytes = 12 * 1024 * 1024;

const Json& payload(const Json& reply) {
    const auto data = reply.find("data");
    return data != reply.end() && data->is_object() ? *data : reply;
}

// Only explicit string fields can ever become credentials or automatic downloads.
string field(const Json& reply, Fields names) {
    for (const auto* obj : {&payload(reply), &reply}) {
        for (auto key : names) {
            const auto it = obj->find(key);
            if (it == obj->end() || !it->is_string())
                continue;
            const auto& value = it->get_ref<const string&>();
            if (!value.empty() && value.size() <= 16000 && value.find('\0') == string::npos)
                return value;
        }
    }
    return {};
}

void label(wstring& dest, const Json& obj, Fields names) {
    for (auto key : names) {
        const auto it = obj.find(key);
        if (it == obj.end() || (!it->is_string() && !it->is_number()))
            continue;
        const auto text = it->is_string() ? it->get<string>() : it->dump();
        if (text.empty() || text.size() > 320 || text.find("://") != string::npos ||
            std::any_of(text.begin(), text.end(), [](unsigned char c) { return c < 32 || c == 127; }))
            continue;
        dest = mx::widen(text);
        break;
    }
}

void updateAccount(Result& result, const Json& reply) {
    const auto& data = payload(reply);
    if (data.contains("plan"))
        label(result.plan, data.at("plan"), {"name"});
    label(result.plan, data, {"planName", "plan_name"});
    label(result.expire, data, {"expired", "expired_at"});
    label(result.used, data, {"usedTraffic", "useTf"});
    label(result.left, data, {"residue"});
    // A partial appsync can follow applogin with a new meter reading. Don't
    // prioritize a stale login label or percentage over that newer reading.
    if (data.contains("usedTraffic") || data.contains("useTf"))
        result.quotaUsed.clear();
    if (data.contains("usedTraffic") || data.contains("useTf") || data.contains("residue") ||
        data.contains("transfer_enable"))
        result.quotaRemainingPercent.clear();
    label(result.quotaUsed, data, {"useTf"});
    label(result.quotaTotal, data, {"transfer_enable"});
    label(result.quotaRemainingPercent, data, {"tfPercentage"});
    label(result.resetAt, data, {"next_reset_at", "reset_at", "next_reset_time", "reset_time"});
    label(result.resetDays, data, {"days"});
    wstring mainGroup;
    label(mainGroup, data, {"clash_group_name"});
    if (!mainGroup.empty() && mainGroup.find(L',') == wstring::npos)
        result.mainGroup = mx::narrow(mainGroup);
    auto token = field(reply, {"token"});
    if (!token.empty())
        result.token = std::move(token);
}

// The exporter already projects a small allowlist of proxy fields. Also reject a
// response that reflects a known account credential *inside* an allowed field.
struct AccountSecrets {
    std::vector<string> values;
    ~AccountSecrets() {
        for (auto& value : values)
            SecureZeroMemory(value.data(), value.size());
    }
    void remember(string value) {
        if (!value.empty() && std::find(values.begin(), values.end(), value) == values.end())
            values.push_back(std::move(value));
    }
    bool matches(const string& value) const {
        return std::any_of(values.begin(), values.end(), [&](const string& secret) {
            return value == secret || (secret.size() >= 8 && value.find(secret) != string::npos);
        });
    }
    bool contains(const Json& node, bool namedMap = false) const {
        if (node.is_string())
            return matches(node.get_ref<const string&>());
        if (!node.is_structured())
            return false;
        for (auto child = node.cbegin(); child != node.cend(); ++child) {
            // Provider names are user data. Fixed schema keys like "password" are not.
            if (node.is_object() && namedMap && matches(child.key()))
                return true;
            const bool names =
                node.is_object() && (child.key().ends_with("-providers") || child.key() == "sub-rules");
            if (contains(*child, names))
                return true;
        }
        return false;
    }
    void filter(Result& result) const {
        std::erase_if(result.previewNames, [this](const string& name) { return matches(name); });
        if (matches(result.mainGroup))
            result.mainGroup.clear();
        for (auto* text : {&result.plan, &result.expire, &result.used, &result.left, &result.quotaUsed,
                           &result.quotaTotal, &result.quotaRemainingPercent, &result.resetAt, &result.resetDays})
            if (matches(mx::narrow(*text)))
                text->clear();
        if (!result.used.empty() || !result.left.empty() || !result.quotaUsed.empty() ||
            !result.quotaRemainingPercent.empty()) {
            using namespace std::chrono;
            result.usageAt = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
        }
        if (result.files.count && contains(Json::parse(result.files.yaml).at("proxies"))) {
            result.files = {};
            result.routing = Json::object();
            result.original = Json::object();
            result.nodeDns = Json::object();
            result.issue = L"节点参数中包含账号凭据，已停止加载和导出。";
            return;
        }
        if (contains(result.nodeDns)) {
            result.nodeDns = Json::object();
            result.issue += L"节点解析地址含账号凭据，未使用该解析设置。";
        }
        if (contains(result.routing))
            result.routing = {{"routing-error", "分组或规则包含账号凭据，已停止加载订阅规则。"}};
        if (contains(result.original)) {
            result.original = Json::object();
            result.issue += L"订阅内容含账号凭据，未保存原始配置。";
        }
    }
};

Result convert(const Json& reply, const string& source) {
    Result result;
    result.source = source;
    detail::Parsed data;
    try {
        data = detail::inspect(reply);
    } catch (const ml::BoxImportError& e) {
        result.issue = mx::widen(e.what());
        return result;
    }
    result.preview = data.preview;
    result.skipped = data.skipped;
    result.previewNames = std::move(data.previewNames);
    result.files = mx::makeFiles(data.proxies);
    if (result.files.count) {
        result.routing = std::move(data.routing);
        // Only accept resolver settings from the authenticated account profile.
        if (source == "profile")
            result.nodeDns = std::move(data.nodeDns);
        result.original = std::move(data.original);
        if (result.skipped)
            result.issue = L"已跳过缺少连接参数或格式不受支持的记录。";
    } else if (!data.proxies.empty()) {
        result.issue = L"节点包含不支持的参数或外部依赖，无法生成独立配置。";
    } else if (data.opaque) {
        result.issue = L"收到受保护或无法识别的配置，请使用服务商提供的标准配置或订阅。";
    } else if (data.provider) {
        result.issue = L"仅支持包含有效节点的 inline 提供器，请检查 payload 和代理组的 use 引用。";
    } else if (data.preview) {
        result.issue = L"只有节点预览，缺少完整的连接参数。";
    } else {
        result.issue = L"未收到可用节点，请检查套餐状态或导入标准配置。";
    }
    return result;
}

// Credentials, account metadata and the chosen standard profile have independent
// lifetimes. Never combine proxy parameters or routing from different replies.
void choose(Result& result, Result candidate) {
    if (!candidate.files.count) {
        if (result.files.count)
            return;
        if (result.previewNames.size() > candidate.previewNames.size())
            candidate.previewNames = std::move(result.previewNames);
        candidate.preview = std::max(result.preview, candidate.preview);
        candidate.skipped = std::max(result.skipped, candidate.skipped);
        if (!candidate.preview && candidate.source != "profile" && !result.issue.empty())
            return;
    }
    result.files = std::move(candidate.files);
    result.routing = std::move(candidate.routing);
    result.nodeDns = std::move(candidate.nodeDns);
    result.original = std::move(candidate.original);
    result.previewNames = std::move(candidate.previewNames);
    result.preview = candidate.preview;
    result.skipped = candidate.skipped;
    result.source = std::move(candidate.source);
    result.issue = std::move(candidate.issue);
}

Result load(const wstring& base, Result result, const Json* initial, const Transport& transport,
            const wstring& loginPassword = {}) {
    AccountSecrets secrets;
    secrets.remember(result.token);
    string subscription;
    auto accept = [&](const Json& reply, const string& source) {
        if (source != "profile")
            updateAccount(result, reply);
        else {
            const auto& data = payload(reply);
            const auto profile = data.find("profile");
            if (profile != data.end()) {
                result.hasProfile =
                    profile->is_string()
                        ? profile->get_ref<const string&>().find_first_not_of(" \t\r\n") != string::npos
                        : profile->is_structured() && !profile->empty();
                result.clearedProfile = !result.hasProfile &&
                                        (profile->is_null() || profile->is_string() || profile->is_structured());
            }
            const auto generation = data.find("gen");
            if (generation != data.end() && generation->is_number_integer() && *generation > 0 &&
                *generation <= std::numeric_limits<std::int64_t>::max())
                result.profileGen = generation->get<std::int64_t>();
        }
        for (auto key : {"token", "usertoken", "access_token", "auth_data", "authorization", "secret", "password"})
            secrets.remember(field(reply, {key}));
        auto url = field(reply, {"subscribe_url", "subscription_url", "subscribeUrl", "subscriptionUrl", "subUrl",
                                 "sub_url", "clash_url"});
        if (!url.empty())
            subscription = std::move(url);
        // The 5.6.3 profile API may deliver an mm2.<salt>.<nonce>.<ct> envelope instead of
        // plain YAML. Open it in-process with the current session token (rotated by appsync
        // above) and feed the inner standard body to the same converter. A malformed
        // envelope is left untouched so it is reported as an opaque profile, never as nodes.
        Json opened;
        const Json* document = &reply;
        bool mm2Failed = false;
        if (source == "profile") {
            const auto& data = payload(reply);
            const auto profile = data.find("profile");
            if (profile != data.end() && profile->is_string()) {
                const auto& value = profile->get_ref<const string&>();
                if (mm2::isProtected(value)) {
                    try {
                        auto envelope = mm2::decode(value, result.token);
                        opened = reply;
                        if (reply.contains("data") && reply.at("data").is_object())
                            opened["data"]["profile"] = envelope.body;
                        else
                            opened["profile"] = envelope.body;
                        if (envelope.gen > 0 && result.profileGen <= 0)
                            result.profileGen = envelope.gen;
                        document = &opened;
                    } catch (const std::exception&) {
                        mm2Failed = true;
                    }
                }
            }
        }
        auto candidate = convert(*document, source);
        if (mm2Failed)
            candidate.issue = L"mm2 加密配置解密失败，请重新登录或稍后重试。";
        choose(result, std::move(candidate));
    };
    if (initial)
        accept(*initial, "login");
    if (result.token.empty())
        throw std::runtime_error("没有有效的账号会话，请重新登录。");
    try {
        accept(service(base, result.token, "sync", {}, transport), "sync");
    } catch (const std::exception&) {
        if (!initial)
            throw;
        result.syncFailed = true;
    }
    try {
        // appsync may rotate the session. Only the updated token goes to profile.
        accept(service(base, result.token, "profile", {}, transport), "profile");
    } catch (const std::exception&) {
        result.profileFailed = true;
    }
    if (!result.files.count && !subscription.empty()) {
        try {
            auto candidate = detail::fetch(base, mx::widen(subscription), transport);
            if (candidate.files.count)
                choose(result, std::move(candidate));
            else
                result.subscriptionFailed = true;
        } catch (const std::exception&) {
            result.subscriptionFailed = true;
        }
    }
    secrets.remember(mx::narrow(loginPassword));
    secrets.filter(result);
    if (result.subscriptionFailed)
        result.issue += L" 同源订阅读取失败。";
    if (result.syncFailed)
        result.issue += L" 账号同步失败，请稍后重试。";
    if (result.profileFailed)
        result.issue += L" 独立配置同步失败，请稍后重试。";
    return result;
}
} // namespace

Result login(const wstring& base, const wstring& email, const wstring& password, const Transport& transport) {
    const auto at = email.find(L'@');
    if (at == 0 || at == wstring::npos || email.find(L'.', at + 2) == wstring::npos ||
        email.find(L'@', at + 1) != wstring::npos || email.find_first_of(L" \t\r\n") != wstring::npos ||
        email.size() > 320 || password.empty() || password.size() > 16000)
        throw std::runtime_error("请输入有效的邮箱和密码。");
    const auto reply = [&] {
        Json form = {{"email", mx::narrow(email)}, {"password", mx::narrow(password)}};
        struct Erase {
            string& value;
            ~Erase() { SecureZeroMemory(value.data(), value.size()); }
        } erase{form.at("password").get_ref<string&>()};
        return service(base, {}, "login", form, transport);
    }();
    return load(base, {}, &reply, transport, password);
}

Result usage(const wstring& base, const string& token, const Transport& transport) {
    // appsync may rotate the token. Never fetch or install a profile here.
    const auto reply = service(base, token, "sync", {}, transport);
    Result result;
    result.token = token;
    updateAccount(result, reply);
    AccountSecrets secrets;
    secrets.remember(token);
    for (auto key : {"token", "usertoken", "access_token", "auth_data", "authorization", "secret", "password"})
        secrets.remember(field(reply, {key}));
    secrets.filter(result);
    return result;
}

Result sync(const wstring& base, const string& token, const Transport& transport) {
    Result result;
    result.token = token;
    return load(base, std::move(result), nullptr, transport);
}

Result importText(const string& utf8) {
    if (utf8.empty() || utf8.size() > maxBytes || utf8.find('\0') != string::npos ||
        !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), int(utf8.size()), nullptr, 0))
        throw std::runtime_error("请提供不超过 12 MB 的 UTF-8 标准配置。");
    return convert({{"config", utf8}}, "text");
}

void recoverRouting(Result& result) {
    if (!result.files.count || !result.original.is_object() || result.original.empty())
        return;
    // The original snapshot was kept independently of the runtime projection.
    // Don't repair a deliberately blocked credential-bearing configuration.
    if (result.routing.contains("routing-error"))
        return;
    const auto& source = result.original;
    for (const auto* key : {"rules", "proxy-groups", "rule-providers", "sub-rules", "proxy-providers"}) {
        const bool providers = std::string_view(key) == "proxy-providers";
        if (!source.contains(key) || (providers && source.at(key).empty()) ||
            result.routing.contains(providers ? "inline-providers" : key))
            continue;
        auto restored = detail::inspect(source);
        if (restored.routing.empty() || mx::makeFiles(restored.proxies).yaml != result.files.yaml)
            result.routing = {{"routing-error", "订阅快照与当前节点不一致，请重新同步或导入。"}};
        else
            result.routing = std::move(restored.routing);
        return;
    }
}

Result importFile(const wstring& path) {
    if (path.empty() || path.find(L'\0') != wstring::npos)
        throw std::runtime_error("请选择配置文件。");
    std::ifstream file(std::filesystem::path(path), std::ios::binary | std::ios::ate);
    if (!file)
        throw std::runtime_error("无法打开配置文件。");
    const auto size = std::streamoff(file.tellg());
    if (size <= 0 || size > std::streamoff(maxBytes))
        throw std::runtime_error("请选择非空且不超过 12 MB 的配置文件。");
    file.seekg(0);
    string data(static_cast<size_t>(size), '\0');
    if (!file.read(data.data(), size))
        throw std::runtime_error("读取配置文件失败。");
    auto result = importText(data);
    result.source = "file";
    return result;
}

// Original native-export format indices and local, no-overwrite save semantics.
void save(const mx::Outputs& files, int which, const wstring& selectedPath) {
    auto path = selectedPath;
    std::replace(path.begin(), path.end(), L'/', L'\\');
    const string* values[] = {&files.yaml, &files.links, &files.base64, &files.singbox};
    if (which < 0 || which >= 4 || files.count < 1 || values[which]->empty())
        throw std::runtime_error("没有可按此格式导出的节点。");
    if (path.size() < 5 || path.size() > 32000 || !iswalpha(path[0]) || path[1] != L':' || path[2] != L'\\' ||
        path.find(L':', 2) != wstring::npos || path.find(L'\0') != wstring::npos ||
        path.find_first_of(L"/*?<>\"|") != wstring::npos)
        throw std::runtime_error("请选择本地磁盘上的文件。");
    const auto drive = GetDriveTypeW(path.substr(0, 3).c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_RAMDISK)
        throw std::runtime_error("请选择本机目录。");
    const auto ext = path.rfind(L'.');
    const wchar_t* suffix[] = {L".yaml", L".txt", L".txt", L".json"};
    if (ext == wstring::npos ||
        (_wcsicmp(path.c_str() + ext, suffix[which]) && (which != 0 || _wcsicmp(path.c_str() + ext, L".yml"))))
        throw std::runtime_error("请选择与当前格式匹配的扩展名。");
    const auto handle =
        CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_EXISTS || GetLastError() == ERROR_ALREADY_EXISTS)
            throw std::runtime_error("文件已存在，请换一个新文件名。");
        throw std::runtime_error("无法创建文件，请确认目录可写。");
    }
    const auto& bytes = *values[which];
    DWORD written = 0;
    const bool ok = GetFileType(handle) == FILE_TYPE_DISK &&
                    WriteFile(handle, bytes.data(), DWORD(bytes.size()), &written, nullptr) &&
                    written == bytes.size() && FlushFileBuffers(handle);
    CloseHandle(handle);
    if (!ok) {
        if (!DeleteFileW(path.c_str()))
            throw std::runtime_error("写入失败，请检查是否有残留文件。");
        throw std::runtime_error("写入失败，请检查剩余磁盘空间。");
    }
}
} // namespace account
