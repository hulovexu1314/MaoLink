#pragma once
#include <QString>
#include <functional>

class QWidget;
namespace ui {
// Offline pages use local fixtures only and never touch the saved list.
struct CheckState {
    bool configured, connected, alive, strict, protectedNow, guardPending, systemProxy, concord;
    QString mode;
    qint64 session;
    QString group, node, link;
    bool sameRoute(const CheckState& other) const {
        return session == other.session && connected == other.connected && mode == other.mode &&
               group == other.group && node == other.node && strict == other.strict && concord == other.concord &&
               link == other.link && alive == other.alive && protectedNow == other.protectedNow &&
               guardPending == other.guardPending && systemProxy == other.systemProxy;
    }
};
QWidget* networkTools(int port, bool running, bool offline, std::function<CheckState()> snapshot);

namespace netdetail {
struct Location {
    QString ip, area, isp;
};
QString websiteHost(QString input);
Location parseLocation(const QByteArray& response);
} // namespace netdetail
} // namespace ui
