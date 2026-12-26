#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

class QWidget;
class QString;
namespace ml::serviceMode {
void load() noexcept;
bool enabled() noexcept;
bool operationPending() noexcept;
enum class State { Missing, Off, Ready, Pending, Outdated, Unavailable };
State state() noexcept;
QString selectForConnection(bool service, State expected, std::uintptr_t window);
void checkPolicy(const nlohmann::json& config);
bool helperVerified() noexcept;

// A connected pipe is a lease on one job, never a process handle with elevated rights.
class Lease {
  public:
    virtual ~Lease() = default;
    virtual bool alive() const noexcept = 0;
    virtual unsigned long pid() const noexcept = 0;
    virtual void stop(bool cancelProxyStart = false) noexcept = 0;
    virtual nlohmann::json request(const std::wstring& path, const wchar_t* method, const nlohmann::json& body,
                                   int timeout) const = 0;
};
std::unique_ptr<Lease> launch(const std::string& runtime, bool guarded = false, bool concord = false);
// Only a verified reply from the matching service can confirm the guard state.
std::optional<bool> guardState() noexcept;
bool guardRequested() noexcept;
void resetGuardRequest() noexcept;
void releaseGuard();
} // namespace ml::serviceMode

namespace ui {
enum class ConnectionChoice { Cancel, User, Service, Manage };
ConnectionChoice connectionChoice(QWidget* owner, ml::serviceMode::State state, bool strict, bool locked, bool tun);
QWidget* serviceModeControls(std::function<bool()> occupied, bool offline,
                             std::function<void(std::function<void()>)> prepare,
                             std::function<void(bool removed, const QString& message)> changed, std::function<bool()> guarded);
} // namespace ui
