// Host-only JNI adapter. Run the same projection and compare its aliases
// with a fresh graph filtered without the temporary source annotations.
#include "automatic_choices.hpp"
#include "node_health.hpp"
#include "service_probe.hpp"
#include "subscription_merge.hpp"
#include "policy.hpp"
#include <jni.h>

// formats.cpp's export-only dependency. These fixtures build runtime profiles only.
std::string mx::base64Encode(const std::string&) { throw std::logic_error("unexpected export"); }

extern "C" JNIEXPORT jbyteArray JNICALL Java_io_maolink_app_Native_transform(
    JNIEnv* env, jclass, jint op, jbyteArray input, jbyteArray options) {
    using Json = nlohmann::json;
    auto parse = [&](jbyteArray bytes) {
        std::string value(env->GetArrayLength(bytes), '\0');
        env->GetByteArrayRegion(bytes, 0, jsize(value.size()), reinterpret_cast<jbyte*>(value.data()));
        return Json::parse(value);
    };
    try {
        if (op == 0 || op == 2 || op == 80) {
            auto docs = parse(input);
            std::string text;
            if (op == 0) // Test input already contains normalized JSON nodes.
                text = mx::runtimeFiles(docs.at("proxies")).yaml;
            else if (op == 2)
                text = ml::normalizePolicy(docs).dump();
            else {
                ml::SnapshotBuilder builder;
                for (const auto& doc : docs)
                    builder.add(doc);
                text = builder.finish(false).yaml;
            }
            auto result = env->NewByteArray(jsize(text.size()));
            env->SetByteArrayRegion(result, 0, jsize(text.size()), reinterpret_cast<const jbyte*>(text.data()));
            return result;
        }
        if (op == 49) {
            const auto request = parse(options);
            QByteArray sample(env->GetArrayLength(input), Qt::Uninitialized);
            if (!sample.isEmpty())
                env->GetByteArrayRegion(input, 0, jsize(sample.size()), reinterpret_cast<jbyte*>(sample.data()));
            const auto result = ml::probe::verdict(request.at("id"), request.at("code"), sample,
                QByteArray::fromStdString(request.at("redirect").get<std::string>())).toUtf8();
            auto output = env->NewByteArray(jsize(result.size()));
            env->SetByteArrayRegion(output, 0, jsize(result.size()), reinterpret_cast<const jbyte*>(result.constData()));
            return output;
        }
        if (op == 71) {
            const auto text = ml::health::update(parse(input), parse(options)).dump();
            auto result = env->NewByteArray(jsize(text.size()));
            env->SetByteArrayRegion(result, 0, jsize(text.size()), reinterpret_cast<const jbyte*>(text.data()));
            return result;
        }
        if (op != 6) throw std::logic_error("unexpected operation");
        auto config = parse(input);
        const auto excluded = parse(options).get<std::set<std::string>>();
        const auto projection = ml::mobile::automaticChoices(config, excluded);
        const auto& aliases = projection.at("aliases");
        auto& groups = config.at("proxy-groups");
        const auto original = groups;
        ml::filterAutomaticGroups(groups, excluded, config.at("proxies"));
        for (size_t i = 0; i < original.size(); ++i) {
            if (original[i].at("type") != "url-test") continue;
            Json mapped = Json::array();
            for (const auto& member : original[i].at("proxies")) {
                const auto name = member.get<std::string>();
                const auto alias = aliases.value(name, name);
                if (!alias.empty()) mapped.push_back(alias);
            }
            if (mapped != groups[i].at("proxies")) throw std::logic_error("projection mismatch");
        }
        const auto dead = ml::mobile::strictGroups(groups, config.at("proxies"));
        if (Json(dead) != projection.at("unavailable")) throw std::logic_error("eligibility mismatch");
        // Every nonempty strict path must default to an actual leaf, including
        // automatic branches and private selectors. Exercise the final graph.
        ml::proxyOnly(config, {}, original.front().at("name").get<std::string>(), "");
        std::map<std::string,std::string> defaults;
        for (const auto& group : groups)
            defaults.emplace(group.at("name").get<std::string>(),group.at("proxies").front().get<std::string>());
        std::set<std::string> leaves;
        for (const auto& leaf : config.at("proxies")) leaves.insert(leaf.at("name").get<std::string>());
        for (const auto& [name, first] : defaults) {
            if (name == "GLOBAL") continue;
            auto target = first;
            for (size_t i = 0; i < defaults.size() && defaults.contains(target); ++i)
                target = defaults.at(target);
            if (dead.contains(name) == leaves.contains(target))
                throw std::logic_error("incorrect runtime default");
        }
        const auto text = projection.dump();
        auto result = env->NewByteArray(jsize(text.size()));
        env->SetByteArrayRegion(result, 0, jsize(text.size()), reinterpret_cast<const jbyte*>(text.data()));
        return result;
    } catch (const std::runtime_error&) {
        env->ThrowNew(env->FindClass("java/lang/IllegalArgumentException"), "invalid filter");
    } catch (const std::exception&) {
        env->ThrowNew(env->FindClass("java/lang/AssertionError"), "unexpected projection");
    }
    return nullptr;
}
