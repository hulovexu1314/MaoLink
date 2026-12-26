#include "account_detail.hpp"
#include "automatic_choices.hpp"
#include "groups.hpp"
#include "mm2.hpp"
#include "node_dns.hpp"
#include "node_health.hpp"
#include "policy.hpp"
#include "profile_crypto.hpp"
#include "service_probe.hpp"
#include "routing.hpp"
#include "subscription_merge.hpp"
#include <QByteArrayView>
#include <QString>
#include <jni.h>
#include <algorithm>
#include <set>

// The Java activity owns the platform lifecycle. QtCore is used without
// starting a Qt application.
extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void*) {
    ml::mobile::initProfileCrypto(vm);
    return JNI_VERSION_1_6;
}

namespace {
using mx::Json;
using std::string;
constexpr size_t maxBytes = 12 * 1024 * 1024;

string bytes(JNIEnv* env, jbyteArray input) {
    if (!input)
        return {};
    const auto size = env->GetArrayLength(input);
    if (size > jsize(3 * maxBytes))
        throw std::runtime_error("配置超出大小限制");
    string text(size, 0);
    env->GetByteArrayRegion(input, 0, size, reinterpret_cast<jbyte*>(text.data()));
    return text;
}

void error(JNIEnv* env, const char* message) {
    if (env->ExceptionCheck())
        return;
    auto text = QString::fromUtf8(message).left(220);
    auto detail = env->NewString(reinterpret_cast<const jchar*>(text.utf16()), jsize(text.size()));
    auto type = env->FindClass("java/lang/IllegalArgumentException");
    auto ctor = env->GetMethodID(type, "<init>", "(Ljava/lang/String;)V");
    env->Throw(static_cast<jthrowable>(env->NewObject(type, ctor, detail)));
}

// Keep only the validated data model. Subscription listeners, credentials for
// the controller, external files and hooks never become runtime settings.
Json prepare(const account::detail::Parsed& parsed, bool accountProfile, bool nodesOnly) {
    auto files = mx::runtimeFiles(parsed.proxies);
    if (!files.count) {
        if (parsed.opaque)
            throw std::runtime_error("此配置受保护，请改用服务商提供的标准订阅或配置文件");
        if (parsed.provider)
            throw std::runtime_error("缺少可用的内嵌节点提供器，请检查订阅配置");
        if (parsed.preview)
            throw std::runtime_error("仅收到节点预览，缺少连接参数");
        throw std::runtime_error("未找到可用节点，请检查链接、协议和连接参数");
    }
    auto config = Json::parse(files.yaml);
    if (!nodesOnly) {
        ml::routing(config, parsed.routing);
        const auto original = parsed.routing.find("proxy-groups");
        config["_automaticOnly"] = original != parsed.routing.end() && !original->empty() &&
                                   config.at("proxy-groups").size() > original->size();
    }
    if (accountProfile)
        ml::applyNodeDns(config, parsed.nodeDns);
    config["_skipped"] = parsed.skipped;
    return config;
}

Json readProfile(const string& text, const Json& request) {
    if (text.empty() || text.size() > maxBytes || text.find('\0') != string::npos ||
        !QByteArrayView(text).isValidUtf8())
        throw std::runtime_error("请选择不超过 12 MB 的 UTF-8 标准配置");
    return prepare(account::detail::inspect({{"config", text}}), false, request.value("nodesOnly", false));
}

struct ClearText {
    string& text;
    ~ClearText() { ml::mobile::clearBytes(text.data(), text.size()); }
};

// Only the authenticated profile endpoint enters this path. The current
// session is separate from all imported fields, including any echoed token.
string accountProfile(JNIEnv* env, jbyteArray reply, jbyteArray session) {
    if (!reply || !session || env->GetArrayLength(reply) > jsize(2 * maxBytes) ||
        env->GetArrayLength(session) > 64000)
        throw std::runtime_error("账号配置内容无效或过大");
    auto token = bytes(env, session);
    ClearText eraseToken{token};
    if (token.empty()) throw std::runtime_error("账号会话已失效，请重新登录");
    auto raw = bytes(env, reply);
    ClearText eraseRaw{raw};
    auto document = Json::parse(raw);
    auto& payload = document.contains("data") && document.at("data").is_object()
                        ? document.at("data") : document;
    auto field = payload.find("profile");
    if (field != payload.end() && field->is_string()) {
        auto& value = field->get_ref<string&>();
        if (mm2::isProtected(value)) {
            auto opened = mm2::decode(value, token);
            value = std::move(opened.body);
            ClearText eraseProfile{value};
            return prepare(account::detail::inspect(document), true, false).dump();
        }
    }
    return prepare(account::detail::inspect(document), true, false).dump();
}

Json runtime(Json config, const Json& options) {
    config.erase("_skipped");
    const bool automaticOnly = config.value("_automaticOnly", false);
    config.erase("_automaticOnly");
    const auto mode = options.at("mode").get<string>();
    const int port = options.at("port"), controller = options.at("controller");
    const bool vpn = options.at("vpn"), ipv6 = options.at("ipv6");
    if (port < 0 || port > 65535 || (port && port < 1024) || controller < 1024 || controller > 65535 ||
        port == controller || (mode != "rule" && mode != "global" && mode != "direct") ||
        options.at("secret").get<string>().size() < 32)
        throw std::runtime_error("端口或路由模式无效");
    config["mixed-port"] = port;
    config["external-controller"] = "127.0.0.1:" + std::to_string(controller);
    config["secret"] = options.at("secret");
    config["profile"] = {{"store-selected", false}, {"store-fake-ip", false}};
    config["mode"] = mode;
    config["ipv6"] = ipv6;
    config["log-level"] = "silent";
    config["find-process-mode"] = "off";
    config["unified-delay"] = options.value("unified", true);
    config["geo-auto-update"] = false;
    auto& dns = config["dns"];
    dns["enable"] = true;
    dns["ipv6"] = ipv6;
    dns["listen"] = "";
    dns["enhanced-mode"] = "redir-host";
    dns["default-nameserver"] = options.at("bootstrap");
    dns["nameserver"] = options.at("dns");
    if (options.contains("nodeDns"))
        dns["proxy-server-nameserver"] = options.at("nodeDns");
    if (vpn) {
        config["tun"] = {{"enable", true}, {"stack", "gvisor"}, {"file-descriptor", 3},
                         {"auto-route", false}, {"auto-detect-interface", false}, {"mtu", 1500},
                         {"dns-hijack", {"any:53", "tcp://any:53"}}};
    }
    auto& groups = config.at("proxy-groups");
    std::vector<string> selectors;
    for (const auto& group : groups)
        if (group.at("type") == "select" || group.at("type") == "url-test")
            selectors.push_back(group.at("name").get<string>());
    if (selectors.empty())
        throw std::runtime_error("未找到可选代理组");
    const auto groupName = options.value("group", selectors.front());
    if (std::find(selectors.begin(), selectors.end(), groupName) == selectors.end())
        throw std::runtime_error("代理组已更新，请重新选择");
    ml::filterAutomaticGroups(groups, options.value("excluded", std::set<string>{}), config.at("proxies"));
    const bool protectedConnection = options.value("protectedConnection", false);
    if (protectedConnection)
        ml::mobile::strictGroups(groups, config.at("proxies"));
    const auto primary = options.value("primary", selectors.front());
    auto exits = ml::addPolicy(config, options.at("policy"), selectors, primary, groupName, automaticOnly);
    // Resolve the initial selection before the listener accepts any traffic.
    const auto choice = options.value("choice", "");
    if (protectedConnection && ml::directTarget(choice))
        throw std::runtime_error("严格防泄漏需要选择真实代理节点或代理组");
    for (auto& group : config.at("proxy-groups")) {
        if (group.at("name") != groupName || choice.empty())
            continue;
        auto& nodes = group.at("proxies");
        auto pos = std::find(nodes.begin(), nodes.end(), choice);
        if (pos == nodes.end())
            throw std::runtime_error("所选节点已失效，请重新选择");
        if (group.at("type") == "select")
            std::rotate(nodes.begin(), pos, pos + 1);
    }
    if (protectedConnection)
        ml::proxyOnly(config, selectors, groupName, exits.landing);
    if (options.value("concord", false)) {
        config["maolink-strict"] = protectedConnection;
        config["maolink-sdk"] = options.at("sdk");
    }
    // Keep the exact bytes passed to the YAML reader. Android's JSONObject
    // escapes slashes in URLs, a JSON escape that YAML does not accept.
    return {{"config", config.dump()}, {"via", exits.via}, {"landing", exits.landing}};
}

string transform(int op, const string& text, const Json& request) {
    switch (op) {
    case 80: {
        auto docs = Json::parse(text);
        if (!docs.is_array())
            throw std::runtime_error("订阅集合无效");
        ml::SnapshotBuilder builder;
        for (const auto& doc : docs)
            builder.add(doc);
        return builder.finish(false).yaml;
    }
    case 48: {
        Json catalog = Json::array();
        for (const auto& t : ml::probe::targets)
            catalog.push_back({{"name", t.name}, {"host", t.host}, {"path", t.path}, {"service", *t.marker != 0}});
        return catalog.dump();
    }
    case 49: {
        const auto id = request.at("id").get<int>();
        const auto status = request.at("code").get<int>();
        const auto redirect = QByteArray::fromStdString(request.value("redirect", ""));
        return ml::probe::verdict(id, status, QByteArray::fromStdString(text), redirect).toStdString();
    }
    case 0:
        return readProfile(text, request).dump();
    case 1:
        return runtime(Json::parse(text), request).dump();
    case 2:
        return ml::normalizePolicy(Json::parse(text)).dump();
    case 17:
        return ml::serviceCatalog().dump();
    case 6:
        return ml::mobile::automaticChoices(Json::parse(text), request.get<std::set<string>>()).dump();
    case 71:
        return ml::health::update(Json::parse(text), request).dump();
    case 3:
    case 4: {
        auto files = mx::makeFiles(Json::parse(text).at("proxies"));
        const string* formats[] = {&files.yaml, &files.links, &files.base64, &files.singbox};
        if (op == 4) {
            // Match the desktop converter's all-nodes-or-nothing format list.
            auto supported = Json::array();
            for (int i = 0; i < 4; ++i)
                if (!formats[i]->empty() && formats[i]->size() <= maxBytes)
                    supported.push_back(i);
            return supported.dump();
        }
        const int which = request.at("format");
        if (which < 0 || which > 3 || formats[which]->empty())
            throw std::runtime_error("部分节点无法完整转换，请选择 Mihomo 格式");
        return *formats[which];
    }
    default:
        throw std::runtime_error("无法识别的配置操作");
    }
}
} // namespace

extern "C" JNIEXPORT jbyteArray JNICALL Java_io_maolink_app_Native_transform(
    JNIEnv* env, jclass, jint op, jbyteArray input, jbyteArray options) {
    try {
        auto result = op == 5 ? accountProfile(env, input, options)
                              : transform(op, bytes(env, input), options ? Json::parse(bytes(env, options)) : Json::object());
        ClearText eraseResult{result};
        if (result.size() > 2 * maxBytes)
            throw std::runtime_error("转换后的配置过大");
        auto out = env->NewByteArray(jsize(result.size()));
        if (out)
            env->SetByteArrayRegion(out, 0, jsize(result.size()), reinterpret_cast<const jbyte*>(result.data()));
        return out;
    } catch (const Json::exception&) {
        error(env, "配置字段格式不正确，请重新导入");
    } catch (const std::runtime_error& e) {
        error(env, e.what());
    } catch (...) {
        error(env, "配置解析失败，请检查内容");
    }
    return nullptr;
}
