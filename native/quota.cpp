#include "quota.hpp"
#include "widgets.hpp"
#include <algorithm>
#include <cmath>

namespace ui {
namespace {
QString normalize(const std::wstring& value) {
    return QString::fromStdWString(value).normalized(QString::NormalizationForm_KC).trimmed().toUpper();
}

bool unlimited(const QString& value) {
    static const QStringList labels{"无限",     "不限", "不限量", "不限制",    "无限制",   "不限流量",
                                    "无限流量", "無限", "無限制", "UNLIMITED", "NO LIMIT", "∞"};
    return labels.contains(value);
}

QString decimal(double value, int places) {
    QString text = QString::number(value, 'f', places);
    if (text.contains('.')) {
        while (text.endsWith('0'))
            text.chop(1);
        if (text.endsWith('.'))
            text.chop(1);
    }
    return text;
}

// The account values can be display strings. Match the client's 1024-unit
// convention, but never assign a unit to an unlabelled quantity.
struct Amount {
    double value;
    bool bytes;
    QString display() const {
        double n = value;
        if (!bytes)
            return decimal(n, 2);
        static const QStringList units{"B", "KB", "MB", "GB", "TB", "PB", "EB"};
        int scale = 0;
        while (n >= 1024 && scale + 1 < units.size()) {
            n /= 1024;
            ++scale;
        }
        return decimal(n, 2) + " " + units.at(scale);
    }
};
using Quantity = std::optional<Amount>;

Quantity parseAmount(const QString& input) {
    static const QRegularExpression re(
        R"(^([0-9]{1,20}|[0-9]{1,3}(?:,[0-9]{3}){1,6})(\.[0-9]{1,12})?\s*(B|BYTES?|[KMGTPE](?:I?B)?)?$)");
    const auto match = re.match(input);
    if (!match.hasMatch())
        return {};
    const auto unit = match.captured(3);
    const auto number = match.captured(1).remove(',') + match.captured(2);
    double amount = number.toDouble();
    if (!unit.isEmpty()) {
        int scale = int(QStringLiteral("BKMGTPE").indexOf(unit.front()));
        amount = std::ldexp(amount, 10 * scale);
    }
    return Amount{amount, !unit.isEmpty()};
}

bool comparable(const Quantity& a, const Quantity& b) {
    return a && b && (a->bytes == b->bytes || !a->value || !b->value);
}
std::optional<double> remainingPercent(const std::wstring& value) {
    QString text = normalize(value);
    if (text.endsWith('%'))
        text.chop(1);
    bool ok = false;
    const auto n = text.trimmed().toDouble(&ok);
    if (ok && std::isfinite(n) && n >= 0 && n <= 100)
        return n;
    return {};
}

QString percentLabel(double percent) {
    if (percent > 0 && percent < 0.1)
        return "<0.1%";
    if (percent > 99.9 && percent < 100)
        return ">99.9%";
    return decimal(percent, 1) + "%";
}

class QuotaBar final : public QWidget {
    const QuotaSummary info;
    QString status, usedLabel, remainingLabel;

  public:
    explicit QuotaBar(const account::Result& data) : info(quotaSummary(data)) {
        setObjectName("quota");
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(64);
        setAccessibleName("套餐流量");
        if (info.unlimited)
            status = "不限量";
        else if (info.usedPercent)
            status = "已用 " + percentLabel(*info.usedPercent);
        else
            status = "比例未知";
        if (!info.used.isEmpty())
            usedLabel = "已用 " + info.used;
        if (!info.left.isEmpty())
            remainingLabel = "剩余 " + info.left;
        QStringList details{status};
        if (!usedLabel.isEmpty())
            details << usedLabel;
        if (!info.total.isEmpty())
            details << "总计 " + info.total;
        if (!remainingLabel.isEmpty())
            details << remainingLabel;
        setAccessibleDescription(details.join("，"));
        setToolTip(details.join("\n"));
    }

    void paintEvent(QPaintEvent*) override {
        const auto dark = darkMode();
        const QColor ink(dark ? "#e8ecf8" : "#2a3150"), muted(dark ? "#a3adc7" : "#6b7591");
        const double percent = info.usedPercent.value_or(0);
        const bool warn = percent >= 80, critical = percent >= 95;
        const QColor accent(critical ? (dark ? "#ff9a9e" : "#c53346")
                            : warn   ? (dark ? "#ffc678" : "#a76006")
                                     : (dark ? "#a99dff" : "#5944d9"));
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QFont face = font();
        auto text = [&](QRect box, const QString& content, QColor color, bool right = false) {
            painter.setPen(color);
            painter.drawText(box, Qt::AlignVCenter | (right ? Qt::AlignRight : Qt::AlignLeft),
                             painter.fontMetrics().elidedText(content, Qt::ElideRight, box.width()));
        };
        face.setPixelSize(14);
        face.setWeight(QFont::DemiBold);
        painter.setFont(face);
        constexpr int lineHeight = 21;
        const int caption = painter.fontMetrics().horizontalAdvance("套餐流量") + 4;
        text({0, 0, caption, lineHeight}, "套餐流量", ink);
        text({caption, 0, width() - caption, lineHeight}, status,
             info.usedPercent || info.unlimited ? accent : muted, true);

        constexpr double trackHeight = 8;
        const QRectF track(0, 28, width(), trackHeight);
        const double radius = trackHeight / 2;
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(dark ? "#3b435c" : "#e9eaf5"));
        painter.drawRoundedRect(track, radius, radius);
        if (percent > 0) {
            const double filled = std::max(1.0, track.width() * percent / 100);
            QLinearGradient gradient(0, 0, filled, 0);
            gradient.setColorAt(0, QColor(critical ? "#f46f58" : warn ? "#f5b346" : "#6659ee"));
            gradient.setColorAt(1, QColor(critical ? "#e24660" : warn ? "#ee8839" : "#9381ff"));
            QPainterPath clip;
            clip.addRoundedRect(track, radius, radius);
            painter.save();
            painter.setClipPath(clip);
            painter.setBrush(gradient);
            painter.drawRoundedRect(QRectF(0, track.top(), filled, trackHeight), radius, radius);
            painter.restore();
        }

        face.setPixelSize(13);
        face.setWeight(QFont::Normal);
        painter.setFont(face);
        const QRect bottom(0, height() - lineHeight, width(), lineHeight);
        auto left = usedLabel;
        if (!info.total.isEmpty())
            left += left.isEmpty() ? "总计 " + info.total : " / " + info.total;
        const int tail = painter.fontMetrics().horizontalAdvance(remainingLabel);
        if (!remainingLabel.isEmpty() &&
            (left.isEmpty() || painter.fontMetrics().horizontalAdvance(left) + tail + 5 > width())) {
            text(bottom, remainingLabel, warn ? accent : muted);
        } else if (left.isEmpty()) {
            text(bottom, info.unlimited ? "流量不限" : "暂无用量明细", muted);
        } else {
            text(bottom, left, muted);
            text(bottom, remainingLabel, warn ? accent : muted, true);
        }
    }
};
} // namespace

QuotaSummary quotaSummary(const account::Result& data) {
    QuotaSummary summary;
    auto used = parseAmount(normalize(data.quotaUsed));
    if (!used)
        used = parseAmount(normalize(data.used));
    const auto rawLeft = normalize(data.left);
    const auto rawTotal = normalize(data.quotaTotal);
    if (unlimited(rawLeft) || unlimited(rawTotal)) {
        if (used)
            summary.used = used->display();
        summary.unlimited = true;
        return summary;
    }
    auto left = parseAmount(rawLeft);
    auto total = parseAmount(rawTotal);
    if (!total && comparable(used, left))
        total = Amount{used->value + left->value, used->bytes || left->bytes};
    if (comparable(used, total) && (!left || (total->bytes && !left->bytes)))
        left = Amount{std::max(0.0, total->value - used->value), total->bytes};
    if (!used && comparable(total, left) && left->value <= total->value)
        used = Amount{total->value - left->value, total->bytes};
    // The service reports the remaining percentage. Its own front end uses
    // 100 - tfPercentage; a remaining value of zero means fully used.
    if (auto remaining = remainingPercent(data.quotaRemainingPercent))
        summary.usedPercent = 100 - *remaining;
    else if (total && total->value > 0 && comparable(used, total))
        summary.usedPercent = std::min(100.0, 100 * used->value / total->value);
    else if (comparable(used, left) && used->value + left->value > 0)
        summary.usedPercent = 100 * used->value / (used->value + left->value);

    if (used)
        summary.used = used->display();
    if (total)
        summary.total = total->display();
    if (left)
        summary.left = left->display();
    return summary;
}

QWidget* quota(const account::Result& data) {
    return new QuotaBar(data);
}
} // namespace ui
