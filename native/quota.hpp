#pragma once
#include "account.hpp"
#include <QString>
#include <optional>

class QWidget;
namespace ui {
struct QuotaSummary {
    QString used, total, left;
    std::optional<double> usedPercent;
    bool unlimited = false;
};

QuotaSummary quotaSummary(const account::Result& data);
QWidget* quota(const account::Result& data);
} // namespace ui
