#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <array>
#include <stdexcept>

// Both front ends request the same fixed public endpoints through the active core.
// Never follow redirects, persist HTML, or infer account/playback rights from HTTP 200.
namespace ml::probe {
struct Target {
    const char* name;
    const char* host;
    const char* path;
    const char* marker;
};
inline constexpr std::array<Target, 8> targets{{
    {"ChatGPT", "chatgpt.com", "/", "chatgpt"},
    {"Claude", "claude.ai", "/", "claude"},
    {"Gemini", "gemini.google.com", "/", "gemini"},
    {"YouTube", "www.youtube.com", "/", "youtube"},
    {"Netflix", "www.netflix.com", "/", "netflix"},
    {"Disney+", "www.disneyplus.com", "/", "disney+"},
    {"Google", "www.gstatic.com", "/generate_204", ""},
    {"Cloudflare", "cp.cloudflare.com", "/generate_204", ""}
}};
inline constexpr int serviceCount = 6;
inline constexpr int limit = 32768;
inline QString verdict(int id, int code, const QByteArray& sample, const QByteArray& location) {
    const auto& target = targets.at(id);
    if (code <= 0)
        return "无响应";
    if (id >= serviceCount)
        return code == 204 ? "连通" : "响应异常";
    const auto text = sample.left(limit).toLower();
    const auto link = location.left(512).toLower().split('?').first().split('#').first();
    if (code == 451 || text.contains("unsupported_country_region_territory") ||
        text.contains("not available in your country") || text.contains("not available in your region") ||
        text.contains("isn't available in your country") || text.contains("所在地区暂不支持") ||
        link.contains("/unsupported-country") || link.contains("/unavailable-region"))
        return "地区或政策限制";
    if (code == 429)
        return "请求频率受限";
    if (text.contains("cf-chl-") || text.contains("<title>just a moment") ||
        text.contains("verify you are human") || text.contains("/challenge-platform/"))
        return "需要人机验证";
    if (code == 401 || (code >= 300 && code < 400 &&
        (link.contains("/login") || link.contains("/signin") || link.contains("/sign-in") ||
         link.startsWith("https://accounts.google.com/"))))
        return "需要登录";
    if (code == 403)
        return "拒绝访问";
    if (code >= 300 && code < 400)
        return "重定向，待确认";
    if (code >= 500)
        return "服务异常";
    if (code == 200) {
        auto start = text.indexOf("<title");
        if (start >= 0 && (start = text.indexOf('>', start)) >= 0) {
            auto title = text.mid(start + 1, 512).split('<').first().simplified();
            if (title.contains("access denied") || title.contains("access blocked") || title.contains("forbidden") ||
                title.contains("拒绝访问") || title.contains("访问被拒绝"))
                return "拒绝访问";
            if (title.contains("just a moment") || title.contains("captcha"))
                return "需要人机验证";
            if (title.contains("sign in") || title.contains("log in") || title.contains("login") || title.contains("登录"))
                return "需要登录";
            if (title.contains("error") || title.contains("not found") || title.contains("unavailable") ||
                title.contains("出错") || title.contains("maintenance") || title.contains("bad gateway") ||
                title.contains("gateway timeout") || title.contains("blocked") || title.contains("无法访问"))
                return "无法判断";
        }
    }
    if (code == 200 && text.contains(target.marker) &&
        (text.contains("<html") || text.contains("<title") || text.contains("<!doctype")))
        return "入口可访问";
    return "无法判断";
}
inline QString advice(int passed, int tested) {
    if (tested <= 0)
        return "没有执行外部请求。";
    if (passed == tested)
        return "参考站点连通。若只有某个服务异常，请单独检查该服务和实时连接中的命中规则。";
    if (passed > 0)
        return "仅部分站点连通。请核对分流规则或 DNS，再换节点对比。";
    return "未收到预期响应。请检查本机网络，重测当前节点并对比其他节点。";
}
} // namespace ml::probe
