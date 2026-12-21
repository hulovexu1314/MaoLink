#pragma once

#include <QString>
#include <optional>

namespace ml::startup {
inline constexpr auto autostartArgument = "--autostart";

struct Status {
    bool enabled = false;    // Windows permits the current executable at sign-in.
    bool registered = false; // A recognized MaoLink entry, including a previous release.
    bool oldPath = false;    // Different executable or legacy startup command without the sign-in flag.
    bool blocked = false;
    bool canChange = false;
    QString detail;
};

// Reads never create keys. Changing a previous installation requires explicit confirmation.
Status inspect();
Status setEnabled(bool enable, bool replaceOld = false);

namespace detail {
// The test suite uses an in-memory store. Neither implementation can write StartupApproved or policy.
struct Entry {
    std::optional<QString> command;
    std::optional<quint32> approval;
    bool policyDisabled = false;
    bool operator==(const Entry&) const = default;
};
struct Store {
    virtual ~Store() = default;
    virtual Entry read() const = 0;
    virtual void write(const std::optional<QString>& command) = 0;
};
Status inspect(const Store& store, const QString& executable);
Status setEnabled(Store& store, const QString& executable, bool enable, bool replaceOld = false);
} // namespace detail
} // namespace ml::startup
