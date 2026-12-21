#pragma once
#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>

class QWidget;
class QThreadPool;
namespace ml {
class Engine;
}

namespace ui {
// The window owns this pool and drains it before destroying its engine.
QWidget* connections(ml::Engine& engine, QThreadPool* workers);

namespace detail {
// Test seam. No controller address, credentials or session data reach the view.
struct ConnectionSource {
    std::function<bool()> running;
    std::function<std::shared_ptr<const nlohmann::json>(bool allowCached)> list;
    std::function<void(const std::string&)> close;
};
QWidget* connectionPanel(ConnectionSource source, QThreadPool* workers = nullptr);
} // namespace detail
} // namespace ui
