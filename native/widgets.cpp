#include "widgets.hpp"
#include "preferences.hpp"
#include <QIconEngine>
#include <QSvgRenderer>

namespace ui {
namespace {
// Qt 6.8 passes a logical size and a separate scale. Render only the physical
// sizes actually requested by each button, line edit or menu on its own screen.
class GlyphEngine final : public QIconEngine {
    QString keyPrefix;
    QByteArray svg;

  public:
    GlyphEngine(QString id, QByteArray data) : keyPrefix("MaoLink/glyph/" + id), svg(std::move(data)) {}
    QIconEngine* clone() const override {
        return new GlyphEngine(*this);
    }
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State, qreal scale) override {
        const auto pixels = size * scale;
        if (pixels.isEmpty())
            return {};
        const bool disabled = mode == QIcon::Disabled;
        const auto key = keyPrefix + QString("/%1x%2/%3/%4").arg(pixels.width()).arg(pixels.height())
                                         .arg(scale).arg(disabled);
        QPixmap result;
        if (QPixmapCache::find(key, &result))
            return result;
        result = QPixmap(pixels);
        result.fill(Qt::transparent);
        QPainter p(&result);
        p.setRenderHint(QPainter::Antialiasing);
        if (disabled)
            p.setOpacity(.46);
        QSvgRenderer renderer(svg);
        renderer.render(&p);
        p.end();
        result.setDevicePixelRatio(scale);
        QPixmapCache::insert(key, result);
        return result;
    }
    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1);
    }
    void paint(QPainter* p, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        p->drawPixmap(rect.topLeft(), scaledPixmap(rect.size(), mode, state, p->device()->devicePixelRatioF()));
    }
};

// QLabel accepts a pixmap. Retain the original icon so a move to another
// screen never scales the previous screen's raster or replaces latency text.
class ImageWatcher final : public QObject {
  public:
    static void refresh(QLabel* label) {
        const auto dpr = label->devicePixelRatioF();
        const auto source = label->property("imageSource").value<QIcon>();
        const auto size = label->property("imageSize").toSize();
        label->setPixmap(source.pixmap(size, dpr));
        label->setProperty("imageDpr", dpr);
    }
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show || event->type() == QEvent::DevicePixelRatioChange ||
            event->type() == QEvent::ScreenChangeInternal) {
            auto* label = static_cast<QLabel*>(object);
            if (label->text().isEmpty() && label->property("imageDpr").toReal() != label->devicePixelRatioF())
                refresh(label);
        }
        return false;
    }
};

void setImage(QLabel* label, const QIcon& source, const QSize& size) {
    static ImageWatcher watcher;
    label->setProperty("imageSource", source);
    label->setProperty("imageSize", size);
    label->installEventFilter(&watcher);
    ImageWatcher::refresh(label);
}
} // namespace

void style() {
    qApp->setStyle("Fusion");
    QFont face(
        QStringList{"Segoe UI", "Microsoft YaHei UI", "Microsoft YaHei", "Noto Sans SC", "Roboto", "Arial"});
    face.setPixelSize(14);
    face.setStyleStrategy(QFont::PreferAntialias);
    face.setHintingPreference(QFont::PreferVerticalHinting);
    qApp->setFont(face);
    applyTheme("auto");
    // The native Windows shell requests small and large icons in physical pixels.
    const QImage source(":/brand.png");
    QIcon brand;
    for (int edge : {16, 20, 24, 28, 32, 36, 40, 48, 56, 64, 72, 80, 96, 128, 256})
        brand.addPixmap(QPixmap::fromImage(source.scaled(edge, edge, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    qApp->setWindowIcon(brand);
}
QIcon icon(QString name, QString color, int size) {
    if (darkMode() && color != "#ffffff" && color != "white" && color != "#05ae8b" && color != "#5a4ade")
        color = color == "#6555ed" || color == "#7165dc" ? "#b8aaff" : "#b1bbd1";
    if (color == "#6555ed" || color == "#7165dc" || color == "#b8aaff" || color == "#5a4ade")
        color = accentTone(QColor(color)).name();
    static const QJsonObject icons = [] {
        QFile f(":/icons.json");
        f.open(QIODevice::ReadOnly);
        return QJsonDocument::fromJson(f.readAll()).object();
    }();
    static QCache<QString, QIcon> cache(256);
    const auto key = name + "/" + color + "/" + QString::number(size);
    if (const auto* cached = cache.object(key))
        return *cached;
    const auto svg = icons.value(name).toString().replace("currentColor", color).toUtf8();
    if (svg.isEmpty())
        return {};
    const QIcon result(new GlyphEngine(key, svg));
    cache.insert(key, new QIcon(result));
    return result;
}
void setGlyph(QLabel* label, const QString& name, int size, const QString& ink) {
    label->setProperty("themeIcon", name);
    label->setProperty("themeInk", ink);
    setImage(label, icon(name, ink, size), QSize(size, size));
}
void setFlag(QLabel* label, const QPixmap& flag) {
    setImage(label, QIcon(flag), flag.deviceIndependentSize().toSize());
}
QLabel* label(QString text, QString role, bool wrap) {
    auto l = new QLabel;
    l->setTextFormat(Qt::PlainText);
    l->setText(text);
    l->setWordWrap(wrap);
    if (!role.isEmpty())
        l->setProperty("role", role);
    // Data labels (including strong, selectedName, muted, warning and tip)
    // can contain arbitrary account, node or server text.
    if (role == "h2" || role == "h3" || role == "entry" || role == "live" || role == "welcome" ||
        role == "welcomeHint" || role == "footer" || role == "tag" || role == "small" || role.isEmpty() ||
        ((role == "chip" || role == "ok") && text.startsWith("●  ")))
        bindCaption(l);
    return l;
}
QPushButton* button(QString text, Click click, QString role, QString ic, QString id) {
    auto b = new QPushButton(text.replace("&", "&&"));
    b->setProperty("role", role);
    b->setCursor(Qt::PointingHandCursor);
    if (!id.isEmpty())
        b->setObjectName(id);
    if (role != "node" && role != "selected")
        bindCaption(b);
    if (!ic.isEmpty()) {
        const int s = role == "power" ? 32 : role == "nav" || role == "current" ? 20 : 16;
        const QString ink = role == "primary" || role == "power" ? "#ffffff"
                            : role == "nav" || role == "cap"     ? "#68738e"
                                                                 : "#6555ed";
        b->setProperty("themeIcon", ic);
        b->setProperty("themeInk", ink);
        b->setIcon(icon(ic, ink, s));
        b->setIconSize(QSize(s, s));
    }
    if (click)
        QObject::connect(b, &QPushButton::clicked, b, [fn = std::move(click)] { fn(); });
    return b;
}
QLineEdit* input(QString placeholder, QString ic, QString value) {
    auto e = new QLineEdit(value);
    e->setPlaceholderText(placeholder);
    bindCaption(e);
    if (!ic.isEmpty()) {
        e->setProperty("themeIcon", ic);
        e->addAction(icon(ic, "#8690ab"), QLineEdit::LeadingPosition)->setProperty("leadingIcon", true);
    }
    return e;
}
QVBoxLayout* column(QWidget* widget, int gap, int x, int y) {
    auto v = new QVBoxLayout(widget);
    v->setSpacing(gap);
    v->setContentsMargins(x, y, x, y);
    return v;
}
QHBoxLayout* row(QWidget* widget, int gap, int x, int y) {
    auto h = new QHBoxLayout(widget);
    h->setSpacing(gap);
    h->setContentsMargins(x, y, x, y);
    return h;
}
QFrame* surface(QString role) {
    auto f = new QFrame;
    f->setProperty("role", role);
    return f;
}
QFrame* rule() {
    auto f = surface("rule");
    f->setFixedHeight(1);
    return f;
}
static QWidget* makeTitleBlock(QString ic, QString title, QString hint, bool fixed, const QPixmap& image = {}) {
    auto w = new QWidget;
    auto h = row(w);
    auto pic = label("", "tile");
    pic->setAlignment(Qt::AlignCenter);
    pic->setFixedSize(36, 36);
    if (image.isNull())
        setGlyph(pic, ic, 20);
    else
        setFlag(pic, image);
    h->addWidget(pic);
    auto v = column(nullptr, 3);
    auto titleLabel = label(title, "strong");
    titleLabel->setToolTip(title.toHtmlEscaped());
    if (fixed)
        bindCaption(titleLabel);
    // A node or plan name can match a setting title. Only fixed UI titles get help.
    if (auto* help = fixed ? titleHelp(title) : nullptr) {
        auto heading = row(nullptr, 4);
        titleLabel->setMinimumWidth(1);
        heading->addWidget(titleLabel);
        heading->addWidget(help);
        heading->addStretch();
        v->addLayout(heading);
    } else {
        titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        v->addWidget(titleLabel);
    }
    if (!hint.isEmpty()) {
        auto detail = label(hint, "muted", true);
        if (fixed)
            bindCaption(detail);
        v->addWidget(detail);
    }
    h->addLayout(v, 1);
    w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    return w;
}
QWidget* titleBlock(QString ic, QString title, QString hint) {
    return makeTitleBlock(ic, title, hint, true);
}
QWidget* dataTitleBlock(QString ic, QString title, QString hint, const QPixmap& image) {
    return makeTitleBlock(ic, title, hint, false, image);
}
QWidget* brand(bool white) {
    auto w = new QWidget;
    auto h = row(w, 10);
    auto pic = new QLabel;
    setImage(pic, qApp->windowIcon(), QSize(32, 32));
    h->addWidget(pic);
    auto text = label("MaoLink", "brand");
    text->setObjectName("brandName");
    if (white)
        text->setStyleSheet("color:white");
    h->addWidget(text);
    if (white)
        h->addWidget(label("第三方客户端", "tag"));
    h->addStretch();
    return w;
}
QWidget* segments(QStringList names, int index, std::function<void(int)> action, QStringList icons) {
    auto box = surface("seg");
    auto h = row(box, 3, 3, 3);
    for (int i = 0; i < names.size(); ++i) {
        auto b = button(names[i], [i, action] { action(i); }, i == index ? "chosen" : "option", icons.value(i));
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setChecked(i == index);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        h->addWidget(b, 1);
    }
    return box;
}
QScrollArea* scrolling(QWidget* contents) {
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(contents);
    // setWidget turns auto-fill back on. Let the active theme decide whether
    // the backing canvas is opaque or shows the tinted window beneath it.
    scroll->viewport()->setAutoFillBackground(false);
    contents->setAutoFillBackground(false);
    return scroll;
}
bool confirm(QWidget* owner, QString title, QString text) {
    QMessageBox box(QMessageBox::Question, title, "", QMessageBox::Ok | QMessageBox::Cancel, owner);
    box.setTextFormat(Qt::PlainText);
    box.setText(text);
    box.setDefaultButton(QMessageBox::Cancel);
    box.button(QMessageBox::Ok)->setText(caption("确定"));
    box.button(QMessageBox::Cancel)->setText(caption("取消"));
    return box.exec() == QMessageBox::Ok;
}
Brand::Brand() {
    auto v = column(this, 11);
    v->addWidget(brand(true));
    v->addSpacing(30);
    v->addWidget(label("连接你的网络", "welcome"));
    v->addWidget(label("同步节点，选择线路，一键连接。", "welcomeHint"));
    v->addStretch();
    auto footer = row(nullptr, 8);
    auto shield = label("");
    setGlyph(shield, "ShieldCheck", 17, "white");
    footer->addWidget(shield);
    footer->addWidget(label("登录会话仅保存在本机", "footer"));
    footer->addStretch();
    v->addLayout(footer);
    v->setContentsMargins(36, 34, 20, 20);
}
void Brand::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient g(0, 0, width(), height());
    g.setColorAt(0, accentTone(QColor("#3e2ba3")));
    g.setColorAt(.55, accentTone(QColor("#6b55e5")));
    g.setColorAt(1, accentTone(QColor("#9981fc")));
    p.fillRect(rect(), g);
    static QSvgRenderer svg(QStringLiteral(":/space.svg"));
    auto w = std::max(width() * 1.01, height() * .65);
    auto h = w * 540 / 550;
    svg.render(&p, QRectF((width() - w) / 2, height() - h + 1, w, h));
}
Chart::Chart() {
    setToolTip(caption("上方为下载，下方为上传。两条曲线按各自的峰值缩放。"));
    setAccessibleName(toolTip());
}
// Keep the two traffic colors distinct even when the user's accent is green.
QColor Chart::downloadColor() {
    return QColor(darkMode() ? "#38dbb1" : "#05ae8b");
}
QColor Chart::uploadColor() {
    return QColor(darkMode() ? "#b0a2ff" : "#6555ed");
}
void Chart::paintEvent(QPaintEvent*) {
    if (width() < 12 || height() < 24)
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int count = int(std::min<qsizetype>(capacity, values.size()));
    const auto first = values.size() - count;
    const qreal right = width() - 5., step = (right - 2.) / (capacity - 1);
    const qreal lane = height() / 2.;
    auto draw = [&](qint64 Sample::*rate, QColor color, qreal offset) {
        const auto margin = std::clamp(lane * .12, 5., 26.);
        const qreal top = offset + margin, bottom = offset + lane - margin;
        auto tint = color;
        tint.setAlpha(66);
        p.setPen(QPen(tint, 1));
        p.drawLine(QPointF(2, bottom), QPointF(right, bottom));
        if (lane >= 94.) {
            auto grid = palette().color(QPalette::WindowText);
            grid.setAlpha(32);
            p.setPen(QPen(grid, 1, Qt::DashLine));
            for (int i = 1; i <= 3; ++i) {
                const auto y = bottom - (bottom - top) * i / 3.;
                p.drawLine(QPointF(2, y), QPointF(right, y));
            }
        }
        if (!count)
            return;

        // Both traces share time slots. Scale each against its own visible peak
        // so a small upload remains legible during a large download, and vice versa.
        qint64 peak = 1;
        for (int i = 0; i < count; ++i)
            peak = std::max(peak, values.at(first + i).*rate);
        qreal y[capacity]{};
        for (int i = 0; i < count; ++i)
            y[i] = bottom - (bottom - top) * (qreal(values.at(first + i).*rate) / peak);

        const qreal left = right - (count - 1) * step;
        QPainterPath trace(QPointF(left, y[0]));
        // Monotone cubic interpolation passes through the samples without
        // inventing spikes or dipping below zero between neighboring values.
        qreal slope = 0;
        for (int i = 1; i < count; ++i) {
            const qreal x = left + i * step;
            const qreal a = y[i] - y[i - 1], b = i + 1 < count ? y[i + 1] - y[i] : 0;
            const qreal next = a * b > 0 ? 2 * a * b / (a + b) : 0;
            trace.cubicTo(x - 2 * step / 3, y[i - 1] + slope / 3, x - step / 3, y[i] - next / 3, x, y[i]);
            slope = next;
        }
        auto area = trace;
        area.lineTo(right, bottom);
        area.lineTo(left, bottom);
        area.closeSubpath();
        QLinearGradient fill(0, top, 0, bottom);
        fill.setColorAt(0, tint);
        tint.setAlpha(4);
        fill.setColorAt(1, tint);
        p.fillPath(area, fill);
        p.strokePath(trace, QPen(color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

        const QPointF latest(right, y[count - 1]);
        p.setPen(Qt::NoPen);
        tint.setAlpha(44);
        p.setBrush(tint);
        p.drawEllipse(latest, 5., 5.);
        p.setBrush(color);
        p.drawEllipse(latest, 2.7, 2.7);
    };
    draw(&Sample::down, downloadColor(), 0);
    draw(&Sample::up, uploadColor(), lane);
}
} // namespace ui
