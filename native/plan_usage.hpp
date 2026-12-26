#pragma once
#include "export.hpp"
#include <QDateTime>
#include <QStringList>
#include <limits>
#include <set>

namespace ml::plan {
// A provider header is optional. Never keep the raw header (it can contain
// arbitrary provider text), or treat a missing counter as zero.
inline mx::Json parse(const QString& header) {
    auto fields = mx::Json::object();
    if (header.size() > 2048)
        return fields;
    std::set<std::string> seen;
    for (const auto& part : header.split(';')) {
        const auto pos = part.indexOf('=');
        if (pos < 1)
            continue;
        const auto key = part.left(pos).trimmed().toLower().toStdString();
        if (key != "upload" && key != "download" && key != "total" && key != "expire")
            continue;
        // An optional empty expiry is common on perpetual plans. Discard
        // malformed or ambiguous values independently of unrelated counters.
        if (!seen.insert(key).second) {
            fields.erase(key);
            continue;
        }
        const auto digits = part.mid(pos + 1).trimmed();
        bool ok = false;
        const auto value = digits.toLongLong(&ok);
        if (!ok || value < 0 || digits.startsWith('+') || digits.startsWith('-'))
            continue;
        fields[key] = value;
    }
    return fields;
}

struct Usage {
    qint64 used = -1, total = 0, expiry = 0;
    QStringList warnings;
    explicit Usage(const mx::Json& data, qint64 now = QDateTime::currentMSecsSinceEpoch()) {
        auto get = [&](const char* key) -> qint64 {
            auto it = data.find(key);
            return it != data.end() && it->is_number_integer() ? it->get<qint64>() : -1;
        };
        const auto up = get("upload"), down = get("download");
        total = get("total");
        if (up >= 0 && down >= 0 && up <= (std::numeric_limits<qint64>::max)() - down)
            used = up + down;
        auto at = get("expire");
        if (at > 0 && at <= 253402300799LL)
            expiry = at * 1000;
        else if (at >= 1000000000000LL && at <= 253402300799999LL)
            expiry = at;
        if (expiry > 0 && expiry <= now + 7 * 86400000LL)
            warnings << (expiry <= now ? "已到期" : "即将到期");
        if (total > 0 && used >= total - total / 10)
            warnings << (used >= total ? "已用尽" : "流量不足");
    }
    static QString bytes(qint64 value) {
        double n = double(value);
        int unit = 0;
        while (n >= 1024 && unit < 4) { n /= 1024; ++unit; }
        return QString::number(n, 'f', unit && n < 100 ? 1 : 0) +
               QStringList{" B", " KB", " MB", " GB", " TB"}.at(unit);
    }
    QString summary() const {
        auto parts = warnings;
        if (total > 0 && used >= 0)
            parts << "剩余 " + bytes(qMax<qint64>(0, total - used)) + " / " + bytes(total);
        else if (used >= 0)
            parts << "已用 " + bytes(used);
        else if (total > 0)
            parts << "总量 " + bytes(total);
        if (expiry > 0)
            parts << QDateTime::fromMSecsSinceEpoch(expiry).toString("yyyy-MM-dd 到期");
        return parts.join("  ·  ");
    }
};
} // namespace ml::plan
