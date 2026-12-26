#pragma once

#include "core_store.hpp"
#include "runtime.hpp"
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace ml {

struct Stats {
    std::int64_t up = 0, down = 0; // bytes per second
    std::int64_t connections = 0;
    std::int64_t upTotal = 0, downTotal = 0;
    enum class Route { Proxy, Direct, Unknown };
    struct Flow {
        std::string id, domain, process;
        Route route = Route::Unknown;
        std::int64_t up = 0, down = 0;
    };
    std::shared_ptr<const std::vector<Flow>> flows;
    void captureFlows(const nlohmann::json& list);
};

struct Group {
    std::string name, type, now;
    std::vector<std::string> nodes;
    std::string fixed;
};

// Local endpoints owned by the running core, including listeners. A negative
// value means the table was unavailable, not that UDP was idle.
struct UdpEndpoints {
    int ipv4 = -1, ipv6 = -1;
};

// Only pass the standard, standalone JSON-form YAML produced by mx::makeFiles.
// Writes are serialized. Polling and parallel delays hold a snapshot of the current session.
class Engine {
  public:
    Engine() = default;
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    void setTestCoreHome(const std::wstring& dir,
                         std::function<void(const std::string&)> modeRead = {}) {
        testHome_ = dir;
        testModeRead_ = std::move(modeRead);
    }
    void setCore(const CoreImage& image);
    void check(const std::string& yaml) const;
    // With tun && deferTun, restore the preferred group/node, then call enableTun().
    void start(const std::string& yaml, int port = 10090, const std::string& mode = "rule", bool tun = false,
               const nlohmann::json& overlay = {}, const std::string& group = {}, bool deferTun = false,
               const std::set<std::string>& excluded = {}, bool unifiedDelay = false,
               const nlohmann::json& nodeDns = {}, const nlohmann::json& policy = {},
               const std::string& primary = {}, bool validateOnly = false, const RuntimeOptions& opts = {},
               bool protectNetwork = false, const std::string& requiredNode = {},
               const std::string& requiredType = {}, bool proxyOnlyWarmup = false,
               bool requireAutoCandidate = false);
    // Validate a keyword edit before interrupting the running configuration.
    bool automaticGroupsChanged(const std::set<std::string>& excluded) const;
    void enableTun();
    // An automatic system-proxy takeover was refused before any proxy write.
    void cancelProxyStart() noexcept;
    void stop() noexcept;
    bool running() const noexcept;
    UdpEndpoints udpEndpoints() const;

    std::vector<Group> groups() const;
    std::string group() const;
    void setGroup(const std::string& name);
    std::vector<std::string> nodes() const;
    std::string selected() const;
    std::string resolveNode(std::string name) const;
    void select(const std::string& name);
    void clearSelection(const std::string& name = {}); // release a pinned URLTest node
    void setMode(const std::string& mode);
    int delay(const std::string& name, bool http = false) const; // ms, -1 when unreachable
    int landingDelay() const;
    std::shared_ptr<const nlohmann::json> activeConnections(bool allowCached = false) const;
    void closeConnection(const std::string& id);
    void closeConnections() const;
    Stats stats(bool shareDetails = false) const;

  private:
    struct Session;
    mutable std::mutex controls_;
    CoreImage image_;
    std::wstring testHome_;
    std::function<void(const std::string&)> testModeRead_;
    std::atomic<std::shared_ptr<Session>> session_;
    std::shared_ptr<Session> live() const;
    void stopLocked() noexcept;
};

} // namespace ml
