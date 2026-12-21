#pragma once
#include <QDate>
#include <QString>
#include <memory>

class QWidget;
namespace ml {
struct Stats;
}

namespace ui {
namespace detail {
struct TrafficState;
}

// Owned by the window. Instances that never load a file stay in memory,
// including mock sessions. All calls are on the UI thread.
class Traffic {
  public:
    Traffic();
    void load(const QString& path = {});
    void sample(const ml::Stats& snapshot, QDate day = QDate::currentDate());
    void resetSession();
    void save();
    QWidget* page();

  private:
    std::shared_ptr<detail::TrafficState> state;
};
} // namespace ui
