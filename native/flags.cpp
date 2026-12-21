#include "flags.hpp"

#include <QFile>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>

namespace {
// flags.tsv follows the row-major order of flags.png. Each row contains
// the ISO code, English name and additional region/city aliases.
constexpr int columns = 16, scale = 3, tileWidth = 24 * scale, tileHeight = 18 * scale;

QString normalize(QString text) {
    static const QRegularExpression separators(R"([\s._–—-]+)");
    return text.normalized(QString::NormalizationForm_KC).toUpper().replace(separators, " ");
}

struct FlagTable {
    QImage sheet{":/flags/flags.png"};
    QHash<QString, int> codes, names;
    QRegularExpression places;

    FlagTable() {
        QFile keys(":/flags/flags.tsv");
        if (sheet.isNull() || !keys.open(QIODevice::ReadOnly))
            return;
        int index = 0;
        while (!keys.atEnd()) {
            const auto fields = QString::fromUtf8(keys.readLine()).trimmed().split('\t');
            if (fields.size() < 2)
                continue;
            codes.insert(fields.first(), index);
            for (qsizetype i = 1; i < fields.size(); ++i)
                names.insert(normalize(fields.at(i)), index);
            ++index;
        }
        // Check 印度尼西亚 before 印度, and 中国香港 before 中国.
        auto aliases = names.keys();
        std::sort(aliases.begin(), aliases.end(),
                  [](const QString& a, const QString& b) { return a.size() > b.size(); });
        QStringList chinese, latin;
        for (const auto& alias : aliases) {
            auto& list = alias.at(0).script() == QChar::Script_Han ? chinese : latin;
            list.append(QRegularExpression::escape(alias));
        }
        places.setPattern("(?<![A-Z])(?:" + latin.join('|') + ")(?![A-Z])|" + chinese.join('|'));
    }

    QRect tileRect(int index) const {
        if (index < 0)
            return {};
        const QRect source(index % columns * tileWidth, index / columns * tileHeight, tileWidth, tileHeight);
        return sheet.rect().contains(source) ? source : QRect();
    }

    QPixmap tile(int index) const {
        const auto source = tileRect(index);
        if (source.isEmpty())
            return {};
        const auto key = QStringLiteral("MaoLink/flag/%1").arg(index);
        QPixmap pixmap;
        if (QPixmapCache::find(key, &pixmap))
            return pixmap;
        // Keep the full 3x artwork. QIcon samples it directly for both the
        // current monitor's device ratio and the smaller tray menu geometry.
        pixmap = QPixmap(tileWidth, tileHeight);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        path.addRoundedRect(QRectF(pixmap.rect()), 3 * scale, 3 * scale);
        painter.setClipPath(path);
        painter.drawImage(pixmap.rect(), sheet, source);
        painter.setPen(QPen(QColor(88, 98, 122, 48), 1.5 * scale));
        painter.drawPath(path);
        painter.end();
        pixmap.setDevicePixelRatio(scale);
        QPixmapCache::insert(key, pixmap);
        return pixmap;
    }

    int byName(const QString& name) const {
        if (codes.isEmpty())
            return -1;
        const auto text = normalize(name);
        const auto match = places.match(text);
        // A two-letter token may be next to Chinese text or a line number
        // (e.g. HK02), but may not occur inside another Latin word.
        static const QRegularExpression token(R"((?<![A-Z])[A-Z]{2}(?![A-Z]))");
        static const QSet<QString> ambiguous{"SS", "WS", "AI", "MS", "TV"};
        auto tokens = token.globalMatch(text);
        while (tokens.hasNext()) {
            const auto part = tokens.next();
            if (match.hasMatch() && part.capturedStart() >= match.capturedStart())
                break;
            const auto code = part.captured();
            if (!codes.contains(code) || ambiguous.contains(code))
                continue;
            const auto prefix = QStringView(text).first(part.capturedStart()).trimmed();
            if (code == "GB" && !prefix.isEmpty() && prefix.back().isDigit())
                continue;
            if (code == "ID" && prefix.endsWith(u"NODE"))
                continue;
            return codes.value(code);
        }
        return match.hasMatch() ? names.value(match.captured(), -1) : -1;
    }
};

const FlagTable& flags() {
    static const FlagTable table;
    return table;
}

struct Emoji {
    int index = -1;
    qsizetype start = 0, length = 0;
};

Emoji firstFlag(const QString& name) {
    static const QRegularExpression pair(R"(([\x{1F1E6}-\x{1F1FF}]{2})\x{FE0F}?)");
    auto matches = pair.globalMatch(name);
    while (matches.hasNext()) {
        const auto match = matches.next();
        QString code;
        for (const auto point : match.captured(1).toUcs4())
            code.append(QChar(char16_t('A' + point - 0x1f1e6)));
        const auto index = flags().codes.value(code, -1);
        if (index >= 0)
            return {index, match.capturedStart(), match.capturedLength()};
    }
    return {};
}
} // namespace

namespace ui {
QPixmap nodeFlag(const QString& name) {
    const auto emoji = firstFlag(name);
    return flags().tile(emoji.index >= 0 ? emoji.index : flags().byName(name));
}

QString nodeDisplayName(const QString& name) {
    const auto emoji = firstFlag(name);
    if (flags().tileRect(emoji.index).isEmpty())
        return name;
    // Remove only the represented emoji. Keep country codes, other emoji,
    // punctuation, and the original spelling of the rest of the display label.
    return QString(name).remove(emoji.start, emoji.length).trimmed();
}
} // namespace ui
