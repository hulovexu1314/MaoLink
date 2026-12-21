#include "widgets.hpp"

namespace ui {
namespace {
constexpr int corner = 17;

QColor opacity(QColor c, int alpha) {
    c.setAlpha(alpha);
    return c;
}

QColor mix(QColor a, QColor b, qreal t) {
    return QColor(qRound(a.red() + (b.red() - a.red()) * t), qRound(a.green() + (b.green() - a.green()) * t),
                  qRound(a.blue() + (b.blue() - a.blue()) * t));
}

void bloom(QPainter& painter, QPointF center, qreal radius, QColor light) {
    QRadialGradient g(center, radius);
    g.setColorAt(0, light);
    g.setColorAt(.62, opacity(light, light.alpha() / 4));
    g.setColorAt(1, opacity(light, 0));
    painter.fillRect(QRectF(center.x() - radius, center.y() - radius, radius * 2, radius * 2), g);
}

// A translucent sheet with an illuminated, curved lip. The reflection and
// refracted colours fade independently, leaving the text region quiet.
void fold(QPainter& p, const QRectF& bounds, const QPainterPath& edge, QColor lit, QColor shade, int shine) {
    auto surface = edge;
    surface.lineTo(bounds.right() + 2, edge.currentPosition().y());
    surface.lineTo(bounds.bottomRight() + QPointF(2, 2));
    surface.lineTo(edge.pointAtPercent(0).x(), bounds.bottom() + 2);
    QLinearGradient body(bounds.topLeft(), bounds.bottomRight());
    body.setColorAt(.05, opacity(lit, 0));
    body.setColorAt(.42, lit);
    body.setColorAt(.65, shade);
    body.setColorAt(1, opacity(lit, lit.alpha() / 2));
    p.fillPath(surface, body);
    QLinearGradient rim(bounds.bottomLeft(), bounds.topRight());
    rim.setColorAt(0, QColor(255, 255, 255, 0));
    rim.setColorAt(.4, QColor(255, 255, 255, shine));
    rim.setColorAt(.68, QColor(255, 255, 255, shine / 5));
    rim.setColorAt(.91, QColor(255, 255, 255, shine));
    rim.setColorAt(1, QColor(255, 255, 255, 0));
    p.strokePath(edge, QPen(rim, 1.15));
}

class Rim final : public QWidget {
  public:
    explicit Rim(QWidget* root) : QWidget(root) {
        setObjectName("windowRim");
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
        setGeometry(root->rect());
    }

  protected:
    void resizeEvent(QResizeEvent*) override {
        // Interior animation (time chart, speeds) need not repaint this overlay.
        setMask(QRegion(rect()) - rect().adjusted(corner, corner, -corner, -corner));
    }
    void paintEvent(QPaintEvent*) override {
        const auto radius = window()->isMaximized() ? 0 : corner;
        const auto dark = darkMode();
        const QRectF outside = QRectF(rect()).adjusted(.5, .5, -.5, -.5);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setBrush(Qt::NoBrush);
        QLinearGradient edge(outside.topLeft(), outside.bottomRight());
        edge.setColorAt(0, dark ? QColor("#919ab8") : QColor("#939db8"));
        edge.setColorAt(.48, accentTone(QColor(dark ? "#7977ae" : "#958ed0")));
        edge.setColorAt(1, dark ? QColor("#646f99") : QColor("#7886a6"));
        p.setPen(QPen(edge, 1));
        p.drawRoundedRect(outside, radius, radius);
        if (window()->property("glass").toBool()) {
            QLinearGradient glow(outside.topLeft(), outside.bottomLeft());
            glow.setColorAt(0, QColor(255, 255, 255, dark ? 94 : 236));
            glow.setColorAt(.5, QColor(255, 255, 255, dark ? 25 : 112));
            glow.setColorAt(1, QColor(255, 255, 255, dark ? 42 : 176));
            p.setPen(QPen(glow, 1));
            const auto inner = qMax(0, radius - 1);
            p.drawRoundedRect(outside.adjusted(1, 1, -1, -1), inner, inner);
        }
    }
};
} // namespace

QWidget* createRim(QWidget* root) {
    return new Rim(root);
}

void clipWindow(QWidget* content, QSize windowSize, bool maximized) {
    if (maximized) {
        content->clearMask();
        return;
    }
    // The outer layout reserves one logical pixel on every edge for the rim.
    QPainterPath shape;
    shape.addRoundedRect(QRectF(0, 0, windowSize.width() - 2, windowSize.height() - 2), corner - 1, corner - 1);
    content->setMask(QRegion(shape.toFillPolygon().toPolygon()));
}

void paintGlass(QWidget* window, bool glass) {
    QPainter p(window);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area(window->rect());
    const auto w = area.width(), h = area.height();
    const int radius = window->isMaximized() ? 0 : corner;
    const bool dark = darkMode();
    // Re-clear the corners after restoring a previously maximized window.
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(area, Qt::transparent);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    QPainterPath frame;
    frame.addRoundedRect(area, radius, radius);
    p.setClipPath(frame);
    if (!glass) {
        p.fillRect(area, dark ? QColor("#171a27") : QColor("#f6f7fb"));
        return;
    }
    const auto tint = accentTone(QColor("#7866f6"));
    const auto pearl = dark ? QColor("#111827") : QColor("#eff6ff");
    const auto ice = mix(tint, QColor("#34bdea"), .76);
    QLinearGradient bg(area.topLeft(), area.bottomRight());
    bg.setColorAt(0, mix(pearl, tint, dark ? .19 : .12));
    bg.setColorAt(.46, mix(pearl, tint, dark ? .035 : .045));
    bg.setColorAt(1, mix(pearl, ice, dark ? .13 : .2));
    p.fillRect(area, bg);
    bloom(p, {w * .87, h * .04}, w * .46, opacity(ice, dark ? 81 : 78));
    bloom(p, {w * .30, h * .87}, w * .54, opacity(tint, dark ? 89 : 62));
    bloom(p, {w * .74, h * .53}, w * .35, opacity(dark ? tint : QColor("#ffffff"), dark ? 42 : 204));
    QPainterPath wave(QPointF(-5, h * .75));
    wave.cubicTo(w * .27, h * .37, w * .65, h * .94, w + 4, h * .21);
    fold(p, area, wave, opacity(Qt::white, dark ? 13 : 58), opacity(tint, dark ? 28 : 24), dark ? 51 : 143);
    QPainterPath glint(QPointF(w * .04, h + 4));
    glint.cubicTo(w * .50, h * .37, w * .79, h * .97, w + 4, h * .46);
    fold(p, area, glint, opacity(ice, dark ? 35 : 39), opacity(Qt::white, dark ? 7 : 68), dark ? 39 : 160);
}

void Hero::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area(rect());
    const auto dark = darkMode();
    const auto glass = window()->property("glass").toBool();
    const auto accent = accentTone(QColor("#6555ed"));
    const QColor surface(dark ? "#222638" : "#ffffff");
    const auto blue = mix(accent, QColor("#70c8ff"), .66);
    QPainterPath frame;
    frame.addRoundedRect(area.adjusted(.5, .5, -.5, -.5), 16, 16);
    p.setClipPath(frame);
    QLinearGradient base(area.topLeft(), area.bottomRight());
    base.setColorAt(0, opacity(surface, glass ? 232 : 255));
    base.setColorAt(.55, mix(surface, accent, dark ? .08 : .035));
    base.setColorAt(1, mix(surface, accent, dark ? .28 : .16));
    p.fillRect(area, base);

    if (const auto power = findChild<QPushButton*>("power")) {
        const auto center = QPointF(power->mapTo(this, QPoint(0, 0))) + QRectF(power->rect()).center();
        const auto radius = power->width() * .5;
        bloom(p, center + QPointF(65, -50), 180, opacity(blue, dark ? 61 : 85));
        bloom(p, center + QPointF(-15, 53), 155, opacity(accent, dark ? 58 : 38));
        // Concentric contours follow the actual button even with longer translations.
        p.save();
        p.translate(center);
        const auto line = dark ? mix(accent, Qt::white, .55) : accent;
        for (int i = 0; i < 6; ++i) {
            const auto r = radius + 55 + i * 27;
            p.setPen(QPen(opacity(line, (dark ? 43 : 33) - 6 * i), 1));
            p.drawEllipse(QPointF(0, 0), r, r);
        }
        bloom(p, QPointF(0, 5), radius + 22, opacity(accent, on ? 164 : 96));
        p.setPen(QPen(opacity(Qt::white, dark ? 60 : 220), 1));
        p.setBrush(opacity(Qt::white, dark ? 24 : 104));
        p.drawEllipse(QPointF(0, 0), radius + 7, radius + 7);
        p.restore();
    }
    p.setClipping(false);
    p.setPen(QPen(glass ? opacity(Qt::white, dark ? 47 : 230) : mix(surface, accent, .16), 1));
    p.drawPath(frame);
}
} // namespace ui
