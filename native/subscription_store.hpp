#pragma once
#include "platform.hpp"
#include "subscriptions.hpp"
#include <QDateTime>
#include <QDir>
#include <QMutex>
#include <QRegularExpression>

namespace ml {
// Backups are deliberately separate from profile.dpapi. Only random IDs and
// the creation time are visible in filenames. Each file is DPAPI protected.
struct VersionStore {
    using Json = mx::Json;
    struct Row {
        QString key, caption;
        bool valid = false;
    };
    struct Version {
        Subscription entry;
        Json rules;
        QStringList excluded;
    };
    QString path;
    inline static QMutex lock;

    static bool validKey(const QString& name) {
        static const QRegularExpression pattern(R"(^[0-9]{13}-[am]-[0-9a-f]{32}-[0-9a-f]{32}\.dpapi$)");
        return pattern.match(name).hasMatch();
    }
    QStringList files() const {
        QStringList found;
        const auto names = QDir(path).entryList({"*.dpapi"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::Reversed);
        for (const auto& name : names)
            if (validKey(name))
                found << name;
        return found;
    }
    static Json settings(const Json& policy) {
        Json out = {{"rules", policy.at("rules")}, {"rulesEnabled", policy.at("rulesEnabled")}};
        if (policy.contains("services"))
            out["services"] = policy.at("services");
        return out;
    }
    static Json encode(const Subscription& original, const Json& rules, const QStringList& terms) {
        // Build from an allowlist. Do not persist login, subscription URL,
        // original provider document, local file path or landing credentials.
        auto model = original.open();
        model.original = Json::object();
        model.source = "snapshot";
        model.issue.clear();
        Subscription copy;
        copy.name = original.name;
        copy.group = original.group;
        copy.choice = original.choice;
        copy.pinned = original.pinned;
        copy.selectionExpired = original.selectionExpired;
        copy.automatic = original.automatic;
        copy.simple = original.simple;
        copy.snapshot = true;
        copy.capture(model);
        return {{"version", 1}, {"source", copy.state(false)}, {"custom", settings(rules)},
                {"excluded", terms.join("，").toStdString()}};
    }
    QString save(const Subscription& entry, const Json& rules, const QStringList& terms, bool manual) const {
        auto document = encode(entry, rules, terms);
        QMutexLocker guard(&lock);
        if (path.isEmpty() || !QDir().mkpath(path))
            throw std::runtime_error("无法创建备份目录");
        auto prior = files();
        // The filename order determines which versions survive pruning.
        // A burst of saves in one clock tick must not be sorted by random ID.
        auto stamp = QDateTime::currentMSecsSinceEpoch();
        if (!prior.isEmpty())
            stamp = qMax(stamp, prior.first().left(13).toLongLong() + 1);
        const auto key = QString::number(stamp) + (manual ? "-m-" : "-a-") +
                         entry.libraryId + "-" + QUuid::createUuid().toString(QUuid::Id128) + ".dpapi";
        if (!validKey(key))
            throw std::runtime_error("无效的备份标识");
        if (manual && prior.filter("-m-").size() >= 10)
            throw std::runtime_error("已保存 10 份手动备份，请先删除一份");
        local::write(QDir(path).filePath(key), document);
        if (!manual) {
            // Never remove a manual backup to make room for history. Keep
            // three previous revisions per source, twelve across the library.
            QMap<QString,int> counts;
            int total = 0;
            prior.prepend(key);
            for (const auto& name : prior)
                if (name.contains("-a-") && (++counts[name.mid(16,32)] > 3 || ++total > 12))
                    QFile::remove(QDir(path).filePath(name));
        }
        return key;
    }
    Json read(const QString& key) const {
        const auto file = QDir(path).filePath(key);
        if (path.isEmpty() || !validKey(key) || QFileInfo(file).isSymLink())
            throw std::runtime_error("无效的备份标识");
        auto contents = local::read(file);
        if (contents.value("version", 0) != 1)
            throw std::runtime_error("备份内容无效或版本不兼容");
        return contents;
    }
    Version load(const QString& key) const {
        QMutexLocker guard(&lock);
        const auto doc = read(key);
        auto item = Subscription::read(doc.at("source"));
        if (item.archive.isEmpty() || !item.snapshot || !item.url.isEmpty() || !item.file.isEmpty())
            throw std::runtime_error("备份内容不完整");
        return {std::move(item), settings(doc.at("custom")),
                local::keywords(QString::fromStdString(doc.value("excluded", "")))};
    }
    QList<Row> list() const {
        QMutexLocker guard(&lock);
        QList<Row> result;
        for (const auto& key : files()) {
            QString caption = key.contains("-m-") ? "备份" : "历史";
            caption += "  ·  " + QDateTime::fromMSecsSinceEpoch(key.left(13).toLongLong()).toString("yyyy-MM-dd HH:mm:ss");
            try {
                const auto doc = read(key);
                const auto& entry = doc.at("source");
                caption += "  ·  " + QString::fromStdString(entry.at("name").get<std::string>()) +
                           QString("  ·  %1 个节点，%2 条自定义规则").arg(entry.at("count").get<int>())
                                                                       .arg(doc.at("custom").at("rules").size());
                result.append({key,caption,true});
            } catch (...) {
                result.append({key,caption + "  ·  暂时无法读取",false});
            }
        }
        return result;
    }
    void remove(const QString& key) const {
        QMutexLocker guard(&lock);
        if (path.isEmpty() || !validKey(key) || !QFile::remove(QDir(path).filePath(key)))
            throw std::runtime_error("无法删除备份");
    }
};
} // namespace ml
