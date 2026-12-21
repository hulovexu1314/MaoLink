#include "traffic.hpp"
#include "engine.hpp"
#include "platform.hpp"
#include "widgets.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <unordered_map>

namespace {
using Json = nlohmann::json;
using Route = ml::Stats::Route;
using Bytes = quint64;
using Counts = std::array<Bytes, 6>; // upload/download for proxy, direct and unattributed traffic
using Index = QHash<QString, Counts>;
constexpr int maxDays = 30, maxNames = 1000, topN = 100;
constexpr int trafficRanges[] = {1, 7, 30};
const QString otherTrafficKey = "~";

QString field(const Json& data, const char* key) {
    const auto it = data.find(key);
    if (it == data.end() || !it->is_string())
        return {};
    const auto& raw = it->get_ref<const std::string&>();
    return raw.size() < 2048 ? QString::fromStdString(raw) : QString{};
}

bool sensitive(const QString& name) {
    static const QRegularExpression privateText(
        R"((?i:password|secret|token|authorization|bearer|api[-_]key)|[0-9a-fA-F]{28,}|[A-Za-z0-9_-]{40,})");
    return name.contains(privateText);
}

QString mainDomain(QString host) {
    host = host.toLower();
    if (host.endsWith('.'))
        host.chop(1);
    static const QRegularExpression name(R"(^[\p{L}\p{M}\p{N}_-]+(?:\.[\p{L}\p{M}\p{N}_-]+)*$)");
    static const QRegularExpression ip(R"(^[0-9.]+$)");
    if (host.size() > 253 || !name.match(host).hasMatch() || ip.match(host).hasMatch())
        return {};
    static const QSet<QString> multi{"com.cn", "net.cn", "org.cn", "gov.cn", "edu.cn", "ac.cn", "com.hk", "org.hk",
                                     "net.hk", "com.tw", "org.tw", "net.tw", "com.mo", "co.uk", "org.uk", "ac.uk",
                                     "gov.uk", "co.jp",  "ne.jp",  "or.jp",  "ac.jp",  "co.kr", "or.kr",  "com.sg",
                                     "com.my", "com.au", "net.au", "org.au", "co.nz",  "co.in", "com.br", "com.mx",
                                     "co.za",  "com.vn", "com.tr", "com.ru", "co.id",  "com.ph"};
    const auto suffix = host.section('.', -2);
    if (!suffix.isEmpty())
        host = multi.contains(suffix) && host.count('.') > 1 ? host.section('.', -3) : suffix;
    return sensitive(host) ? QString{} : host;
}

QString executable(QString name) {
    name = name.replace('\\', '/').section('/', -1).trimmed();
    static const QRegularExpression safe(R"(^[\p{L}\p{M}\p{N} _+().-]{1,128}$)");
    return name == "." || name == ".." || !safe.match(name).hasMatch() || sensitive(name) ? QString{} : name;
}

std::int64_t counter(const Json& item, const char* key) {
    const auto it = item.find(key);
    if (it == item.end() || !it->is_number_integer())
        return 0;
    return std::max<std::int64_t>(0, it->get<std::int64_t>());
}

Route routeOf(const Json& flow) {
    const auto path = flow.find("chains");
    if (path == flow.end() || !path->is_array() || path->empty() || !path->front().is_string())
        return Route::Unknown;
    // Only the outbound at the start of the chain identifies the route.
    // A later selector may carry an arbitrary display name.
    const auto& leaf = path->front().get_ref<const std::string&>();
    if (leaf == "DIRECT" || leaf == "COMPATIBLE")
        return Route::Direct;
    if (leaf.empty() || leaf == "REJECT" || leaf == "REJECT-DROP" || leaf == "PASS" || leaf == "PASS-RULE")
        return Route::Unknown;
    return Route::Proxy;
}

struct Delta {
    Bytes up = 0, down = 0;
    Bytes total() const { return up + down; }
};

Delta counts(const Counts& c, int filter = 0) {
    if (filter)
        return {c[2 * (filter - 1)], c[2 * (filter - 1) + 1]};
    return {c[0] + c[2] + c[4], c[1] + c[3] + c[5]};
}

void merge(Counts& dest, const Counts& src) {
    for (size_t i = 0; i < src.size(); ++i) {
        // Bound the total even if a malformed file contains implausible counters.
        constexpr auto ceiling = std::numeric_limits<Bytes>::max() / 8;
        dest[i] += std::min(ceiling - dest[i], src[i]);
    }
}

void compact(Index& index) {
    if (index.size() <= maxNames + index.contains(otherTrafficKey))
        return;
    auto names = index.keys();
    names.removeAll(otherTrafficKey);
    std::partial_sort(names.begin(), names.begin() + maxNames, names.end(), [&](const auto& a, const auto& b) {
        return counts(index.value(a)).total() > counts(index.value(b)).total();
    });
    auto leftovers = index.value(otherTrafficKey);
    for (qsizetype i = maxNames; i < names.size(); ++i)
        merge(leftovers, index.take(names.at(i)));
    index[otherTrafficKey] = leftovers;
}

struct Day {
    Counts total{};
    Index domains, processes;
    void add(const QString& host, const QString& process, Route route, Delta delta) {
        if (!delta.total())
            return;
        Counts increment{};
        const auto at = size_t(route) * 2;
        increment[at] = delta.up;
        increment[at + 1] = delta.down;
        merge(total, increment);
        merge(domains[host], increment);
        merge(processes[process], increment);
    }
};

QString format(Bytes n) {
    static const QStringList units{"B", "KB", "MB", "GB", "TB", "PB", "EB"};
    double value = double(n);
    int unit = 0;
    while (value >= 1024 && unit + 1 < units.size()) {
        ++unit;
        value /= 1024;
    }
    return QString::number(value, 'f', unit && value < 100 ? 1 : 0) + " " + units.at(unit);
}
} // namespace

// The controller response stays on the polling worker. Pass only counters,
// ephemeral IDs, main domains and executable names across the UI boundary.
void ml::Stats::captureFlows(const nlohmann::json& list) {
    if (!list.is_array() || list.empty()) {
        flows.reset();
        return;
    }
    auto result = std::make_shared<std::vector<Flow>>();
    result->reserve(list.size());
    for (const auto& raw : list) {
        const auto id = raw.find("id");
        if (id == raw.end() || !id->is_string())
            continue;
        const auto& key = id->get_ref<const std::string&>();
        if (key.empty() || key.size() > 80 ||
            key.find_first_not_of("0123456789abcdefABCDEF-") != std::string::npos)
            continue;
        Flow flow;
        flow.id = key;
        flow.up = counter(raw, "upload");
        flow.down = counter(raw, "download");
        flow.route = routeOf(raw);
        if (const auto meta = raw.find("metadata"); meta != raw.end()) {
            flow.domain = mainDomain(field(*meta, "host")).toStdString();
            auto process = field(*meta, "process");
            if (process.isEmpty())
                process = field(*meta, "processPath");
            flow.process = executable(process).toStdString();
        }
        result->push_back(std::move(flow));
    }
    flows = std::move(result);
}

namespace ui {
namespace detail {
struct TrafficState {
    QMap<QDate, Day> days;
    std::unordered_map<std::string, Delta> previous;
    Delta baseline;
    bool initialized = false, dirty = false, blocked = false;
    int range = 0, dimension = 0, filter = 0;
    QString path, warning;
    QElapsedTimer lastWrite;
    std::function<void()> refresh;
    void changed() {
        if (refresh)
            refresh();
    }

    void prune(QDate date) {
        const auto from = date.addDays(1 - maxDays);
        for (auto it = days.begin(); it != days.end();) {
            if (it.key() < from || it.key() > date) {
                it = days.erase(it);
                dirty = true;
            } else
                ++it;
        }
    }

    void read() {
        const auto doc = local::read(path);
        if (doc.empty())
            return;
        if (doc.at("version") != 1 || !doc.at("days").is_object())
            throw std::runtime_error("invalid statistics");
        auto unpack = [](const Json& stored, Index& index, bool domains) {
            if (!stored.is_object() || stored.size() > maxNames + 1)
                throw std::runtime_error("invalid statistics index");
            Counts sum{};
            for (const auto& [key, row] : stored.items()) {
                const auto name = QString::fromStdString(key);
                if (name != otherTrafficKey && name != (domains ? mainDomain(name) : executable(name)))
                    throw std::runtime_error("invalid statistics field");
                if (!row.is_array() || row.size() != sum.size())
                    throw std::runtime_error("invalid statistics entry");
                Counts amounts{};
                for (size_t i = 0; i < row.size(); ++i) {
                    if (!row.at(i).is_number_unsigned() ||
                        row.at(i).get<Bytes>() > std::numeric_limits<Bytes>::max() / 8)
                        throw std::runtime_error("invalid counter");
                    amounts[i] = row.at(i).get<Bytes>();
                }
                index.insert(name, amounts);
                merge(sum, amounts);
            }
            return sum;
        };
        QMap<QDate, Day> incoming;
        for (const auto& [key, value] : doc.at("days").items()) {
            const auto day = QDate::fromString(QString::fromStdString(key), Qt::ISODate);
            if (!day.isValid() || incoming.contains(day))
                throw std::runtime_error("invalid date");
            auto& dst = incoming[day];
            dst.total = unpack(value.at("domains"), dst.domains, true);
            if (unpack(value.at("processes"), dst.processes, false) != dst.total)
                throw std::runtime_error("inconsistent statistics");
        }
        days = std::move(incoming);
        prune(QDate::currentDate());
    }

    void persist() {
        if (!dirty || blocked || path.isEmpty())
            return;
        lastWrite.restart();
        try {
            Json stored = Json::object();
            auto pack = [](const Index& index) {
                auto result = Json::object();
                for (auto it = index.cbegin(); it != index.cend(); ++it)
                    result[it.key().toStdString()] = it.value();
                return result;
            };
            for (auto it = days.cbegin(); it != days.cend(); ++it)
                stored[it.key().toString(Qt::ISODate).toStdString()] = {{"domains", pack(it->domains)},
                                                                        {"processes", pack(it->processes)}};
            local::write(path, {{"version", 1}, {"days", std::move(stored)}});
            dirty = false;
            warning.clear();
        } catch (...) {
            warning = "无法保存流量统计，请检查本机数据目录权限。";
        }
    }

    void clear() {
        // Retain the current session's counter baselines. Otherwise the next
        // snapshot would add all bytes of still-open connections back again.
        auto previousDays = std::move(days);
        days.clear();
        dirty = true;
        blocked = false;
        if (!path.isEmpty()) {
            persist();
            if (dirty) {
                days = std::move(previousDays);
                warning = "未能清空本机统计，原有记录已保留。";
                blocked = true;
            }
        }
        changed();
    }
};
} // namespace detail

Traffic::Traffic() : state(std::make_shared<detail::TrafficState>()) {}
void Traffic::load(const QString& path) {
    if (!state->path.isEmpty())
        return;
    state->lastWrite.start();
    try {
        state->path = path.isEmpty() ? local::dataDir() + "/traffic.dpapi" : path;
        state->read();
        if (state->dirty)
            state->persist();
    } catch (...) {
        state->blocked = true;
        state->warning = "本机历史统计无法读取。本次数据仅保留在内存中，清空统计后可重新保存。";
    }
    state->changed();
}

void Traffic::resetSession() {
    state->initialized = false;
    state->previous.clear();
}

void Traffic::save() {
    state->prune(QDate::currentDate());
    state->persist();
    state->changed();
}

void Traffic::sample(const ml::Stats& snapshot, QDate day) {
    if (!day.isValid() || snapshot.upTotal < 0 || snapshot.downTotal < 0)
        return;
    auto& s = *state;
    s.prune(day);
    const Delta current{Bytes(snapshot.upTotal), Bytes(snapshot.downTotal)};
    const bool count = s.initialized && current.up >= s.baseline.up && current.down >= s.baseline.down;
    Delta remaining = count ? Delta{current.up - s.baseline.up, current.down - s.baseline.down} : Delta{};
    std::unordered_map<std::string, Delta> seen;
    const bool grew = remaining.total() > 0;
    if (snapshot.flows) {
        seen.reserve(snapshot.flows->size());
        for (const auto& flow : *snapshot.flows) {
            if (flow.up < 0 || flow.down < 0)
                continue;
            const Delta active{Bytes(flow.up), Bytes(flow.down)};
            if (!seen.emplace(flow.id, active).second || !remaining.total())
                continue;
            const auto prior = s.previous.find(flow.id);
            const auto before = prior == s.previous.end() ? Delta{} : prior->second;
            const Delta increment{std::min(remaining.up, active.up - std::min(active.up, before.up)),
                                  std::min(remaining.down, active.down - std::min(active.down, before.down))};
            if (!increment.total())
                continue;
            remaining.up -= increment.up;
            remaining.down -= increment.down;
            s.days[day].add(QString::fromStdString(flow.domain), QString::fromStdString(flow.process), flow.route,
                            increment);
        }
    }
    s.previous = std::move(seen);
    s.initialized = true;
    s.baseline = current;
    if (grew) {
        // Stock Mihomo exposes only live connections. Short-lived connections
        // between snapshots contribute to the total, never to a guessed route.
        auto& data = s.days[day];
        data.add({}, {}, Route::Unknown, remaining);
        compact(data.domains);
        compact(data.processes);
        s.dirty = true;
    }
    if (s.lastWrite.isValid() && s.lastWrite.elapsed() >= 60000)
        s.persist();
    if (grew || !s.warning.isEmpty())
        s.changed();
}

namespace {
constexpr int roleName = Qt::UserRole + 1, roleAmount = Qt::UserRole + 2, roleBreakdown = Qt::UserRole + 3,
              roleWidths = Qt::UserRole + 4;

QColor color(int kind) {
    if (kind == 0)
        return darkMode() ? QColor("#aa98ff") : QColor("#6555ed");
    if (kind == 1)
        return darkMode() ? QColor("#54d4b9") : QColor("#079c87");
    return darkMode() ? QColor("#798298") : QColor("#a5afc1");
}

class RankDelegate final : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {200, 55}; }
    void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        auto area = opt.rect.adjusted(2, 4, -8, -5);
        auto font = opt.font;
        font.setPixelSize(13);
        const auto text = darkMode() ? QColor("#e4e9fa") : QColor("#252b43");
        const auto secondary = darkMode() ? QColor("#a7b1cb") : QColor("#747e99");
        p->setFont(font);
        p->setPen(secondary);
        auto line = QRect(area.left(), area.top(), area.width(), 21);
        p->drawText(line, Qt::AlignVCenter, QString::number(idx.row() + 1));
        line.adjust(33, 0, 0, 0);
        font.setWeight(QFont::DemiBold);
        p->setFont(font);
        p->setPen(text);
        const auto amount = idx.data(roleAmount).toString();
        p->drawText(line, Qt::AlignRight | Qt::AlignVCenter, amount);
        const auto fm = p->fontMetrics();
        int available = line.width() - fm.horizontalAdvance(amount) - 12;
        p->drawText(line, Qt::AlignVCenter,
                    fm.elidedText(idx.data(roleName).toString(), Qt::ElideRight, available));
        auto bar = QRectF(line.left(), line.bottom() + 2, line.width(), 5);
        QPainterPath clip;
        clip.addRoundedRect(bar, 2.5, 2.5);
        p->save();
        p->setClipPath(clip);
        p->fillRect(bar, darkMode() ? QColor("#393f58") : QColor("#eef0f7"));
        auto x = bar.left();
        const auto widths = idx.data(roleWidths).toList();
        for (int i = 0; i < 3; ++i) {
            auto w = bar.width() * widths.at(i).toDouble();
            if (w > 0) {
                p->fillRect(QRectF(x, bar.top(), std::max(w, 1.0), bar.height()), color(i));
                x += w;
            }
        }
        p->restore();
        font.setPixelSize(11);
        font.setWeight(QFont::Normal);
        p->setFont(font);
        p->setPen(secondary);
        const auto details = idx.data(roleBreakdown).toString();
        p->drawText(line.translated(0, 28), Qt::AlignVCenter,
                    p->fontMetrics().elidedText(details, Qt::ElideRight, line.width()));
        p->restore();
    }
};

class TrafficPage final : public QWidget {
    std::shared_ptr<detail::TrafficState> state;
    std::array<QLabel*, 3> total{}, split{};
    QLabel* period = label("", "muted");
    QLabel* note = label("", "muted", true);
    QLabel* problem = label("", "warning", true);
    QListWidget* ranking = new QListWidget;
    QStackedLayout* results = new QStackedLayout;
    QDate shown;
    QTimer midnight;

    QFrame* overview(int index, const QString& title) {
        auto card = surface();
        auto body = column(card, 3, 12, 10);
        auto head = row(nullptr, 5);
        body->addLayout(head);
        if (index) {
            auto dot = label("●");
            dot->setStyleSheet("color:" + color(index - 1).name() + ";font-size:11px;");
            head->addWidget(dot);
        }
        head->addWidget(label(title, "muted"), 1);
        total[index] = label("", "rate");
        total[index]->setObjectName(QString("trafficTotal%1").arg(index));
        split[index] = label("", "small");
        split[index]->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        body->addWidget(total[index]);
        body->addWidget(split[index]);
        return card;
    }

    void redraw() {
        const auto& s = *state;
        shown = QDate::currentDate();
        auto from = shown.addDays(1 - trafficRanges[s.range]);
        period->setText(from == shown ? shown.toString("yyyy.MM.dd")
                                      : from.toString("MM.dd") + " – " + shown.toString("MM.dd"));
        Counts sum{};
        Index items;
        for (auto date = s.days.lowerBound(from); date != s.days.cend() && date.key() <= shown; ++date) {
            merge(sum, date->total);
            const auto& source = s.dimension ? date->processes : date->domains;
            for (auto row = source.cbegin(); row != source.cend(); ++row)
                if (counts(*row, s.filter).total())
                    merge(items[row.key()], *row);
        }
        for (int i = 0; i < 3; ++i) {
            const auto amount = counts(sum, i);
            total[i]->setText(format(amount.total()));
            const auto detail = QString("↓ %1   ↑ %2").arg(format(amount.down), format(amount.up));
            split[i]->setText(detail);
            split[i]->setToolTip(detail);
        }
        auto names = items.keys();
        auto order = [&](const auto& a, const auto& b) {
            const auto first = counts(items.value(a), s.filter).total();
            const auto second = counts(items.value(b), s.filter).total();
            return first == second ? a < b : first > second;
        };
        const auto n = std::min(int(names.size()), topN);
        std::partial_sort(names.begin(), names.begin() + n, names.end(), order);
        const double max = n ? double(counts(items.value(names.first()), s.filter).total()) : 1.0;
        ranking->setUpdatesEnabled(false);
        while (ranking->count() > n)
            delete ranking->takeItem(ranking->count() - 1);
        for (int i = 0; i < n; ++i) {
            auto* item = ranking->item(i);
            if (!item)
                item = new QListWidgetItem(ranking);
            const auto& name = names.at(i);
            const auto usage = items.value(name);
            const auto amount = counts(usage, s.filter);
            const QString title = name.isEmpty()            ? (s.dimension ? "未知进程" : "未知域名")
                                  : name == otherTrafficKey ? "其他"
                                                            : name;
            const auto detail = s.filter
                                    ? QString{}
                                    : QString("代理 %1   直连 %2   ·   ")
                                          .arg(format(counts(usage, 1).total()), format(counts(usage, 2).total()));
            const auto breakdown = detail + QString("↓ %1   ↑ %2").arg(format(amount.down), format(amount.up));
            item->setData(roleName, title);
            item->setData(roleAmount, format(amount.total()));
            item->setData(roleBreakdown, breakdown);
            item->setToolTip(title.toHtmlEscaped() + "\n" + breakdown);
            item->setData(Qt::AccessibleTextRole, title + " " + format(amount.total()) + " " + breakdown);
            QVariantList widths;
            for (int slot = 1; slot <= 3; ++slot)
                widths.append(!s.filter || slot == s.filter ? double(counts(usage, slot).total()) / max : 0.0);
            item->setData(roleWidths, widths);
        }
        ranking->setUpdatesEnabled(true);
        results->setCurrentIndex(n ? 0 : 1);
        const auto unknown = counts(sum, 3).total();
        QString info = "仅统计本机经 MaoLink 的流量，保留 30 天，按用量显示前 100 项。套餐扣费以服务商为准。";
        if (unknown)
            info += "\n合计包含 " + format(unknown) + " 未归类流量，如两次采样间已结束的短连接。";
        note->setText(info);
        problem->setText(s.warning);
        problem->setVisible(!s.warning.isEmpty());
    }

    QWidget* selector(const QStringList& labels, int& selected, const QString& id) {
        auto tabs = segments(labels, selected, [this, &selected](int index) {
            selected = index;
            ranking->scrollToTop();
            redraw();
        });
        tabs->setObjectName(id);
        return tabs;
    }

  public:
    explicit TrafficPage(std::shared_ptr<detail::TrafficState> model) : state(std::move(model)) {
        setObjectName("trafficPanel");
        auto outer = column(this, 10);
        auto head = row();
        outer->addLayout(head);
        auto range = selector({"今天", "近 7 天", "近 30 天"}, state->range, "trafficRange");
        range->setMinimumWidth(224);
        range->setMaximumWidth(300);
        head->addWidget(range, 1);
        head->addWidget(period);
        head->addStretch();
        head->addWidget(button(
            "清空统计",
            [this] {
                if (confirm(this, "清空本机流量统计",
                            "将清空本机最近 30 天的全部流量统计。此操作无法撤销，套餐额度不受影响。"))
                    state->clear();
            },
            "text", "Trash2", "trafficClear"));
        outer->addWidget(problem);
        auto metrics = row(nullptr, 8);
        outer->addLayout(metrics);
        metrics->addWidget(overview(0, "合计"), 1);
        metrics->addWidget(overview(1, "代理"), 1);
        metrics->addWidget(overview(2, "直连"), 1);
        auto card = surface();
        outer->addWidget(card, 1);
        auto content = column(card, 8, 14, 12);
        auto tabs = row();
        content->addLayout(tabs);
        auto dim = selector({"按域名", "按进程"}, state->dimension, "trafficDimension");
        dim->setFixedWidth(152);
        tabs->addWidget(dim);
        tabs->addStretch();
        auto route = selector({"全部", "代理", "直连"}, state->filter, "trafficFilter");
        route->setFixedWidth(183);
        tabs->addWidget(route);
        ranking->setObjectName("trafficRanking");
        ranking->setFrameShape(QFrame::NoFrame);
        ranking->setSelectionMode(QAbstractItemView::NoSelection);
        ranking->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        ranking->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        ranking->setUniformItemSizes(true);
        ranking->setMinimumHeight(116);
        ranking->setItemDelegate(new RankDelegate(ranking));
        ranking->setStyleSheet("QListWidget{background:transparent;border:none;}");
        auto hint = label("当前范围暂无流量记录，连接后将自动统计。", "muted", true);
        hint->setAlignment(Qt::AlignCenter);
        hint->setMinimumHeight(116);
        results->addWidget(ranking);
        results->addWidget(hint);
        content->addLayout(results, 1);
        content->addWidget(rule());
        content->addWidget(note);
        state->refresh = [guard = QPointer<TrafficPage>(this)] {
            if (guard)
                guard->redraw();
        };
        connect(&midnight, &QTimer::timeout, this, [this] {
            if (shown != QDate::currentDate())
                redraw();
        });
        midnight.start(30000);
        redraw();
    }
};
} // namespace

QWidget* Traffic::page() {
    return new TrafficPage(state);
}
} // namespace ui
