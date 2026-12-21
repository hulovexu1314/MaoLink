#pragma once
#include <QtWidgets>
#include <functional>

namespace ui {
using Click = std::function<void()>;
QIcon icon(QString name, QString color = "#7165dc", int size = 20);
void setGlyph(QLabel* label, const QString& name, int size, const QString& ink = "#7165dc");
void setFlag(QLabel* label, const QPixmap& flag);
QLabel* label(QString text, QString role = "", bool wrap = false);
QPushButton* button(QString text, Click click, QString role = "subtle", QString ic = "", QString id = "");
QLineEdit* input(QString placeholder, QString ic = "", QString value = "");
QVBoxLayout* column(QWidget* widget = nullptr, int gap = 10, int x = 0, int y = 0);
QHBoxLayout* row(QWidget* widget = nullptr, int gap = 10, int x = 0, int y = 0);
QFrame* surface(QString role = "card");
QWidget* titleBlock(QString ic, QString title, QString hint);
QWidget* dataTitleBlock(QString ic, QString title, QString hint, const QPixmap& image = {});
QWidget* brand(bool white = false);
QWidget* segments(QStringList names, int index, std::function<void(int)> action, QStringList icons = {});
QScrollArea* scrolling(QWidget* contents);
QFrame* rule();
QWidget* createRim(QWidget* root);
void clipWindow(QWidget* content, QSize windowSize, bool maximized);
void paintGlass(QWidget* window, bool glass);
QPushButton* optionSwitch(QString name, QString id, bool on, std::function<void(bool)> fn);
void style();
bool darkMode();
bool systemDark();
struct ThemeSchedule {
    bool timed = false;
    QTime day{7, 0}, night{19, 0};
    void read(const QSettings& prefs);
    void write(QSettings& prefs) const;
    bool darkAt(QTime now) const;
};
QColor accentTone(const QColor& original);
void applyTheme(const QString& preference);
bool confirm(QWidget* owner, QString title, QString text);
struct Brand : QWidget {
    Brand();
    void paintEvent(QPaintEvent*) override;
};
struct Hero : QWidget {
    bool on;
    explicit Hero(bool connected) : on(connected) {}
    void paintEvent(QPaintEvent*) override;
};
struct Chart : QWidget {
    struct Sample {
        qint64 down = 0, up = 0;
    };
    static constexpr int capacity = 40;
    QList<Sample> values;
    Chart();
    static QColor downloadColor();
    static QColor uploadColor();
    void paintEvent(QPaintEvent*) override;
};
} // namespace ui
