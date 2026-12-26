#pragma once
#include <QByteArray>
#include <QCryptographicHash>
#include <QtEndian>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <climits>
#include <limits>
#include <map>
#include <string>
#include <vector>

// Shared by the desktop client and Android's JNI adapter. The caller supplies
// one completed HTTPS round, never HTTP comparisons or partial/cancelled tests.
namespace ml::health {
using Json = nlohmann::json;
using std::string;
constexpr int week = 7 * 86400;
constexpr size_t maxKeys = 16384, maxSamples = 600000;
struct Sample {
    qint64 at;
    int ms; // 0 = no response
};
using Series = std::vector<Sample>;
inline string digest(const string& key) {
    return QCryptographicHash::hash(QByteArray::fromStdString(key), QCryptographicHash::Sha256)
        .left(16).toHex().toStdString();
}

// Six bytes per sample before base64. No endpoint, subscription or network
// identifiers are written in clear text, even inside the encrypted local file.
inline string pack(const Series& samples) {
    QByteArray raw(qsizetype(samples.size() * 6), Qt::Uninitialized);
    auto* out = raw.data();
    for (const auto& s : samples) {
        qToBigEndian<quint32>(quint32(s.at), out);
        qToBigEndian<quint16>(quint16(s.ms), out + 4);
        out += 6;
    }
    return raw.toBase64().toStdString();
}
inline Series unpack(const string& value, qint64 now) {
    auto raw = QByteArray::fromBase64Encoding(QByteArray::fromStdString(value),
                                              QByteArray::AbortOnBase64DecodingErrors);
    if (!raw || raw.decoded.size() % 6 || raw.decoded.size() > 6 * (week / 30 + 1))
        throw std::runtime_error("测速历史格式无效");
    Series samples;
    for (qsizetype i = 0; i < raw.decoded.size(); i += 6) {
        const char* data = raw.decoded.constData() + i;
        const qint64 at = qFromBigEndian<quint32>(data);
        if (at > now - week && at <= now && (samples.empty() || at > samples.back().at))
            samples.push_back({at, qFromBigEndian<quint16>(data + 4)});
    }
    return samples;
}
inline int median(const std::vector<int>& times) {
    return times.empty() ? 0 : (times[(times.size() - 1) / 2] + times[times.size() / 2]) / 2;
}
inline Json metrics(const Series& samples, qint64 now) {
    if (samples.empty())
        throw std::runtime_error("无有效测速样本");
    std::vector<int> times;
    std::array<std::vector<int>, 7> days;
    std::array<int, 7> totals{};
    for (const auto& s : samples) {
        const int day = 6 - int((now - s.at) / 86400);
        ++totals[day];
        if (s.ms) {
            times.push_back(s.ms);
            days[day].push_back(s.ms);
        }
    }
    std::sort(times.begin(), times.end());
    const int count = int(samples.size()), ok = int(times.size());
    const int uptime = (ok * 100 + count / 2) / count, typical = median(times);
    const int spread = ok ? times[(9 * ok - 1) / 10] - typical : 0;
    const auto high = std::upper_bound(times.begin(), times.end(), typical + std::max(80, typical / 2));
    const int spikes = ok ? (int(times.end() - high) * 100 + ok / 2) / ok : 0;
    // Stability is primarily availability. Delay is a separate criterion in
    // auto selection, so a slow but steady link can still have a high score.
    const int penalty = std::min(24, 18 * spread / std::max(80, typical)) + spikes / 3;
    const int score = count < 3 ? -1 : std::max(0, uptime - penalty);
    Json trend = Json::array();
    for (int d = 0; d < 7; ++d) {
        std::sort(days[d].begin(), days[d].end());
        trend.push_back(!totals[d] ? -1 : median(days[d]));
    }
    return {{"count", count}, {"ok", ok}, {"uptime", uptime}, {"median", typical}, {"spread", spread},
            {"spikes", spikes}, {"score", score}, {"trend", trend}, {"last", samples.back().at}};
}

inline void choose(Json& out, const Json& request) {
    const auto& round = request.at("round");
    const auto& stats = out.at("nodes");
    const auto current = request.value("current", "");
    const int level = std::clamp(request.value("level", 1), 0, 2);
    constexpr int margin[] = {60, 30, 12}, advantage[] = {25, 12, 5};
    constexpr int historyWeight[] = {50, 35, 20}, penaltyWeight[] = {6, 4, 2};
    string best;
    int lowest = INT_MAX, keep = INT_MAX;
    bool historical = false;
    for (const auto& [name, value] : round.items()) {
        const int ms = value.get<int>();
        if (ms <= 0 || ms > 65535 || !stats.contains(name))
            continue;
        const auto& m = stats.at(name);
        const int score = m.at("score");
        int cost = ms;
        if (score >= 0) {
            historical = true;
            cost += (m.at("median").get<int>() - ms) * historyWeight[level] / 100;
            cost += (100 - score) * penaltyWeight[level];
        }
        if (cost < lowest) {
            lowest = cost;
            best = name;
        }
        if (name == current)
            keep = cost;
    }
    out["pick"] = "";
    if (best.empty()) {
        out["reason"] = "暂无可用候选，保留当前线路";
        return;
    }
    if (keep == INT_MAX && round.contains(current) && !request.value("confirmed", false)) {
        out["retry"] = true;
        out["reason"] = "当前节点超时，12 秒后复测确认";
        return;
    }
    string reason = historical ? "结合近 7 天稳定性和当前延迟" : "样本不足，按本轮延迟";
    if (keep == INT_MAX)
        reason = round.contains(current) ? "当前节点连续超时" : "当前线路未参与优选";
    else if (keep - lowest <= std::max(margin[level], lowest * advantage[level] / 100)) {
        reason += best == current ? "，当前最优" : "，差距较小";
        best = current;
    }
    out["pick"] = best;
    out["reason"] = reason + (best == current ? "，保留 " : "，推荐 ") + best + " · " +
                    std::to_string(round.at(best).get<int>()) + " ms";
}

// Keep every day represented under memory pressure. Truncating to the newest
// N samples would reduce a large subscription's seven-day view to a few hours.
inline void bound(std::map<string, Series>& all) {
    if (all.size() > maxKeys) {
        std::vector<std::pair<qint64, string>> newest;
        for (const auto& [key, samples] : all)
            newest.emplace_back(samples.back().at, key);
        std::sort(newest.begin(), newest.end());
        for (size_t i = 0; i < newest.size() - maxKeys; ++i)
            all.erase(newest[i].second);
    }
    size_t total = 0;
    for (const auto& [key, samples] : all)
        total += samples.size();
    if (total > maxSamples) {
        const auto cap = maxSamples / all.size();
        for (auto& [key, samples] : all) {
            if (samples.size() <= cap)
                continue;
            // At most eight UTC date buckets intersect a rolling week.
            const size_t days = 1 + size_t(samples.back().at / 86400 - samples.front().at / 86400);
            const size_t perDay = cap / days;
            Series reduced;
            for (size_t first = 0; first < samples.size();) {
                size_t end = first + 1;
                while (end < samples.size() && samples[end].at / 86400 == samples[first].at / 86400)
                    ++end;
                const auto kept = std::min(perDay, end - first);
                for (size_t k = 1; k <= kept; ++k)
                    reduced.push_back(samples[first + k * (end - first) / kept - 1]);
                first = end;
            }
            samples.swap(reduced);
        }
    }
}
inline Json update(const Json& store, const Json& request) {
    if (!store.is_object() || (!store.empty() && (store.value("version", 0) != 1 ||
        !store.at("records").is_object() || store.at("records").size() > maxKeys)))
        throw std::runtime_error("测速历史无法读取");
    // A clock outside the 32-bit on-disk range is not a damaged history.
    // Leave valid data untouched so correcting the system clock is sufficient.
    const auto& timestamp = request.at("now");
    if (!timestamp.is_number_integer() || timestamp < 0 || timestamp > std::numeric_limits<quint32>::max())
        return {{"history", store.empty() ? Json{{"version", 1}, {"records", Json::object()}} : store},
                {"nodes", Json::object()}, {"outage", false}, {"retry", false}, {"pick", ""},
                {"reason", "系统时间异常，本轮未计入健康度"}};
    const auto now = timestamp.get<qint64>();
    std::map<string, Series> all;
    if (!store.empty()) {
        for (const auto& [key, encoded] : store.at("records").items()) {
            auto samples = unpack(encoded.get_ref<const string&>(), now);
            if (!samples.empty() && key.size() == 32)
                all.emplace(key, std::move(samples));
        }
    }
    const auto& round = request.at("round");
    const auto& endpoints = request.at("endpoints");
    // Reject the round as a unit. A stale endpoint or an impossible delay must
    // never count as a success, conceal an outage, or unpin the current node.
    bool invalid = !round.is_object();
    for (const auto& [name, value] : round.items()) {
        if (!endpoints.contains(name) || !value.is_number_integer() || value < -1 || value > 65535) {
            invalid = true;
            break;
        }
    }
    const bool outage = !invalid && round.size() > 1 && std::none_of(round.begin(), round.end(),
        [](const Json& ms) { return ms.get<int>() > 0; });
    const auto prefix = digest(request.at("scope").dump());
    std::map<string, string> index;
    for (const auto& [name, address] : endpoints.items()) {
        const auto key = digest(prefix + Json::array({name, address}).dump());
        if (!invalid && !outage && round.contains(name)) {
            auto& series = all[key];
            // A burst of manual clicks must not overwrite days of measurements.
            if (series.empty() || now - series.back().at >= 30)
                series.push_back({now, std::clamp(round.at(name).get<int>(), 0, 65535)});
        }
        if (all.contains(key))
            index.emplace(key, name);
    }
    bound(all);
    Json nodes = Json::object();
    for (const auto& [key, name] : index) {
        const auto it = all.find(key);
        if (it != all.end())
            nodes[name] = metrics(it->second, now);
    }
    Json records = Json::object();
    for (const auto& [key, samples] : all)
        records[key] = pack(samples);
    Json out = {{"history", {{"version", 1}, {"records", std::move(records)}}},
                {"nodes", std::move(nodes)}, {"outage", outage}, {"retry", false}, {"pick", ""}};
    if (invalid)
        out["reason"] = "测速结果异常，本轮未计入健康度";
    else if (outage)
        out["reason"] = "本轮全部超时，未计入健康度，请检查本机网络";
    else if (request.value("smart", false))
        choose(out, request);
    else
        out["reason"] = "本轮测速已完成";
    return out;
}
} // namespace ml::health
