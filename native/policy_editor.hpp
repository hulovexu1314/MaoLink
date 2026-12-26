#pragma once
#include <functional>
#include <QStringList>
#include <nlohmann/json.hpp>

class QWidget;
namespace ui {
QStringList unavailableServices(const nlohmann::json& selections, const QStringList& groups,
                                const nlohmann::json& endpoints);
// Save submits the complete draft. Rebuild the page from accepted settings on
// success; the page's "unsaved" property includes edits in an open form.
QWidget* ruleEditor(const nlohmann::json& settings, std::function<void(nlohmann::json)> save,
                    const QStringList& groups = {}, const nlohmann::json& endpoints = nlohmann::json::object());
QWidget* landingEditor(const nlohmann::json& settings, std::function<void(nlohmann::json)> save,
                       std::function<void()> test, bool canTest);
} // namespace ui
