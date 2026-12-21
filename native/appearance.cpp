#include "widgets.hpp"
#include "preferences.hpp"
#include <cmath>
#include <windows.h>

namespace ui {
namespace {
bool dark = false;
QString appliedAccent;

double luminance(const QColor& color) {
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * linear(color.redF()) + .7152 * linear(color.greenF()) + .0722 * linear(color.blueF());
}

QString tintedSheet(QString css) {
    if (accentHex() == "#6555ed")
        return css;
    // The theme reserves violet for accents. Leave the slate neutrals and
    // semantic status colors (warnings, errors, success) alone.
    static const QRegularExpression hex("#[0-9a-fA-F]{6}\\b");
    auto matches = hex.globalMatch(css);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const QColor ink(match.captured());
        if (ink.hue() >= 240 && ink.hue() <= 265 && ink.blue() - ink.green() >= 8)
            css.replace(match.capturedStart(), match.capturedLength(), accentTone(ink).name());
    }
    return css;
}

QString sheet(const QString& name) {
    QFile source(name);
    if (!source.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(source.readAll());
}

QPalette colors() {
    QPalette p;
    auto value = [](const char* light, const char* night) { return QColor(dark ? night : light); };
    const QColor text = value("#20263d", "#edf0fb"), base = value("#ffffff", "#222638");
    const QColor muted = value("#798199", "#a8b0c7"), hint = value("#9099ae", "#929cb7");
    const QColor accent = accentTone(value("#6555ed", "#7765f5"));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(role, text);
        p.setColor(QPalette::Disabled, role, hint);
    }
    // Explicitly define the palette for Fusion widgets, including controls
    // which read their own palette (popup lists, tables and scroll viewports).
    p.setColor(QPalette::Window, value("#f6f7fb", "#171a27"));
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::Button, base);
    p.setColor(QPalette::AlternateBase, value("#f1f2f8", "#2b3044"));
    p.setColor(QPalette::Light, value("#ffffff", "#49516b"));
    p.setColor(QPalette::Midlight, value("#f1f2f8", "#3e455f"));
    p.setColor(QPalette::Mid, value("#dfe2ed", "#353c54"));
    p.setColor(QPalette::Dark, value("#aab1c6", "#121521"));
    p.setColor(QPalette::Shadow, value("#747d96", "#0b0e18"));
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, accent);
    p.setColor(QPalette::Accent, accent);
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, value("#24233f", "#383e59"));
    p.setColor(QPalette::ToolTipText, Qt::white);
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Link, accentTone(value("#5944d9", "#b9afff")));
    p.setColor(QPalette::LinkVisited, accentTone(value("#7041ae", "#d1b2ff")));
    return p;
}

void refreshIcons() {
    // Retint the existing page in place so changing Windows themes preserves
    // edit buffers, search state, focus and scroll position.
    for (auto* widget : QApplication::allWidgets()) {
        const auto name = widget->property("themeIcon").toString();
        if (name.isEmpty())
            continue;
        if (auto* button = qobject_cast<QAbstractButton*>(widget)) {
            const auto color = button->property("themeInk").toString();
            button->setIcon(icon(name, color, button->iconSize().width()));
        } else if (auto* label = qobject_cast<QLabel*>(widget)) {
            if (label->text().isEmpty())
                setGlyph(label, name, label->property("imageSize").toSize().width(),
                         label->property("themeInk").toString());
        } else if (auto* input = qobject_cast<QLineEdit*>(widget)) {
            for (auto* action : input->actions())
                if (action->property("leadingIcon").toBool())
                    action->setIcon(icon(name, "#8690ab"));
        }
    }
}
} // namespace

bool darkMode() {
    return dark;
}

bool systemDark() {
    // Fusion may keep reporting the palette used at process startup. Query the
    // Windows app preference independently of the taskbar and of our palette.
    constexpr auto personalize = LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)";
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, personalize, L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value,
                     &size) == ERROR_SUCCESS &&
        size == sizeof(value) && value <= 1)
        return value == 0;
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

void ThemeSchedule::read(const QSettings& prefs) {
    *this = {};
    timed = prefs.value("themeSource").toString() == "timed";
    const auto start = QTime::fromString(prefs.value("dayStart").toString(), "HH:mm");
    const auto end = QTime::fromString(prefs.value("nightStart").toString(), "HH:mm");
    if (start.isValid() && end.isValid() && start != end) {
        day = start;
        night = end;
    }
}

void ThemeSchedule::write(QSettings& prefs) const {
    prefs.setValue("themeSource", timed ? "timed" : "system");
    prefs.setValue("dayStart", day.toString("HH:mm"));
    prefs.setValue("nightStart", night.toString("HH:mm"));
}

bool ThemeSchedule::darkAt(QTime now) const {
    if (!timed)
        return systemDark();
    // Both ranges include the starting minute. Daylight can span midnight.
    return day < night ? now < day || now >= night : now >= night && now < day;
}

QColor accentTone(const QColor& original) {
    if (accentHex() == "#6555ed")
        return original;
    // Match the original luminance for each role. For example, yellow needs
    // a considerably darker shade behind white text than in the swatch.
    const QColor tint(accentHex());
    const auto target = luminance(original);
    const float hue = qMax(0.f, tint.hslHueF());
    const float saturation = tint.hslSaturationF() * qMin(1.f, original.hslSaturationF() / .72f);
    float low = 0, high = 1;
    for (int i = 0; i < 11; ++i) {
        const float middle = (low + high) / 2;
        if (luminance(QColor::fromHslF(hue, saturation, middle)) < target)
            low = middle;
        else
            high = middle;
    }
    return QColor(QColor::fromHslF(hue, saturation, (low + high) / 2).rgb());
}

void applyTheme(const QString& preference) {
    // Leave the system hint untouched so returning to auto picks up the real
    // Windows setting even after a manual light or dark override.
    const bool next = preference == "dark" || (preference == "auto" && systemDark());
    const bool changed = next != dark || appliedAccent != accentHex();
    dark = next;
    appliedAccent = accentHex();
    static const QString light = sheet(":/theme.qss");
    static const QString night = light + "\n" + sheet(":/dark.qss");
    QApplication::setPalette(colors());
    const auto style = tintedSheet(dark ? night : light);
    if (qApp->styleSheet() != style)
        qApp->setStyleSheet(style);
    if (changed)
        refreshIcons();
}
} // namespace ui
