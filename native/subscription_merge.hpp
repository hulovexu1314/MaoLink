#pragma once
#include "export.hpp"
#include <map>
#include <set>
#include <stdexcept>

namespace ml {
// Input is the already normalized *local* model, never raw provider JSON.
// Rebuild a single manual selector. Never inherit a subscription URL, group,
// account DNS, controller or a rule referring to the original node names.
class SnapshotBuilder {
    mx::Json nodes = mx::Json::array();
    std::set<std::string> seen, names;
    std::map<std::string, unsigned> suffixes;
    size_t bytes = 0, sources = 0;
  public:
    void add(const mx::Json& config) {
        const auto& list = config.at("proxies");
        if (!list.is_array() || list.empty() || ++sources > 20)
            throw std::runtime_error("请选择 2 至 20 份有可用节点的订阅");
        for (const auto& node : list) {
            auto encoded = node.dump();
            if (!seen.insert(encoded).second)
                continue;
            bytes += encoded.size();
            if (nodes.size() >= 8192 || bytes > 12 * 1024 * 1024)
                throw std::runtime_error("合并后超过 8192 个节点或 12 MB，请减少所选订阅");
            auto name = node.at("name").get<std::string>();
            if (!names.insert(name).second) {
                auto& next = suffixes[name];
                auto base = name;
                if (base.size() > 780) {
                    size_t end = 780;
                    while (end && (static_cast<unsigned char>(base[end]) & 0xc0) == 0x80)
                        --end;
                    base.resize(end);
                }
                do { name = base + " (" + std::to_string(2 + next++) + ")"; }
                while (!names.insert(name).second);
            }
            nodes.push_back(node);
            nodes.back()["name"] = std::move(name);
        }
    }
    mx::Outputs finish(bool exports) const {
        if (sources < 2 || nodes.empty())
            throw std::runtime_error("请至少选择两份订阅");
        auto files = exports ? mx::makeFiles(nodes) : mx::runtimeFiles(nodes);
        if (files.count != int(nodes.size()))
            throw std::runtime_error("合并配置过大或有无效节点，原订阅已保留");
        return files;
    }
};
} // namespace ml
