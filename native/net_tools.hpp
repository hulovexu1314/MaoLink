#pragma once
#include <QString>

class QWidget;
namespace ui {
// Offline pages use local fixtures only and never touch the saved list.
QWidget* networkTools(int port, bool running, bool offline);

namespace netdetail {
struct Location {
    QString ip, area, isp;
};
QString websiteHost(QString input);
Location parseLocation(const QByteArray& response);
} // namespace netdetail
} // namespace ui
