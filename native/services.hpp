#pragma once

#include <functional>
#include <string>
#include <nlohmann/json.hpp>
#include <QString>

class QWidget;

// The host owns the signed-in session and delivers both callbacks on the UI thread.
using ServiceCall = std::function<void(std::string, nlohmann::json, std::function<void(nlohmann::json)>,
                                       std::function<void(QString)>)>;

// "deviceList" opens the separate device manager. Unknown initial tabs fall back to notices.
QWidget* makeServices(QWidget* parent, ServiceCall call, std::string initial = "notice");
