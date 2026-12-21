#pragma once
#include <functional>
#include <nlohmann/json.hpp>

class QWidget;
namespace ui {
// Save submits the complete draft. Rebuild the page from accepted settings on
// success; the page's "unsaved" property includes edits in an open form.
QWidget* ruleEditor(const nlohmann::json& settings, std::function<void(nlohmann::json)> save);
QWidget* landingEditor(const nlohmann::json& settings, std::function<void(nlohmann::json)> save,
                       std::function<void()> test, bool canTest);
} // namespace ui
