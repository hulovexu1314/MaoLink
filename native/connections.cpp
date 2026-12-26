#include "connections.hpp"
#include "engine.hpp"
#include "policy.hpp"
#include "widgets.hpp"

#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>

namespace ui {
namespace {
using Json = nlohmann::json;
enum Field { Destination, Network, Route, Rule, Upload, Download, Fields };
struct Entry {
    std::string id;
    std::array<QString, Fields> cells;
    QString host, address, process, payload;
    quint64 upload = 0, download = 0;
    bool operator==(const Entry&) const = default;
};

QString bytes(quint64 count) {
    double number = double(count);
    static const QStringList units{"B", "KB", "MB", "GB", "TB", "PB", "EB"};
    int unit = 0;
    while (number >= 1024 && unit + 1 < units.size()) {
        number /= 1024.;
        ++unit;
    }
    return QString::number(number, 'f', unit && number < 100 ? 1 : 0) + " " + units.at(unit);
}

quint64 amount(const Json& source, const char* key) {
    auto it = source.find(key);
    if (it == source.end() || !it->is_number_integer())
        return 0;
    if (it->is_number_unsigned())
        return it->get<quint64>();
    return quint64(std::max<qint64>(0, it->get<qint64>()));
}

// Metadata may contain proxy credentials, process paths and request headers. Only
// copy the few display fields below. Never show a URL, userinfo or arbitrary error.
QString safeText(const Json& value) {
    if (!value.is_string())
        return {};
    const auto& raw = value.get_ref<const std::string&>();
    if (raw.empty() || raw.size() > 800)
        return {};
    const auto text = QString::fromStdString(raw).trimmed();
    static const QRegularExpression sensitive(
        R"([<>\x00-\x1f\x7f@?=#\\\x{2028}-\x{202e}\x{2066}-\x{2069}]|://|(?i:password|token|secret|bearer|authorization|api[-_]key)|[A-Za-z0-9_-]{32,})");
    return text.contains(sensitive) ? QString{} : text;
}

QString field(const Json& object, const char* key) {
    auto it = object.find(key);
    return it == object.end() ? QString{} : safeText(*it);
}

QString destination(const Json& meta) {
    static const QRegularExpression hostName(R"(^[\p{L}\p{M}\p{N}._-]+$)");
    static const QRegularExpression ipAddress(R"(^[A-Fa-f0-9:.]+$)");
    auto host = field(meta, "host");
    if (host.isEmpty())
        host = field(meta, "sniffHost");
    if (!hostName.match(host).hasMatch() || host.contains(':')) {
        if (!ipAddress.match(host).hasMatch())
            host = field(meta, "destinationIP");
        if (!ipAddress.match(host).hasMatch())
            return "—";
        if (host.contains(':'))
            host = "[" + host + "]";
    }
    auto port = amount(meta, "destinationPort");
    if (!port)
        port = field(meta, "destinationPort").toUInt();
    if (port > 0 && port <= 65535)
        host += ":" + QString::number(port);
    return host;
}

QList<Entry> project(const Json& response) {
    const auto& list = response.at("connections");
    if (!list.is_array() && !list.is_null())
        throw std::runtime_error("invalid connection list");
    QList<Entry> rows;
    rows.reserve(qsizetype(list.size()));
    const Json empty = Json::object();
    for (const auto& item : list) {
        if (!item.is_object())
            continue;
        Entry entry;
        if (auto id = item.find("id"); id != item.end() && id->is_string()) {
            const auto& raw = id->get_ref<const std::string&>();
            if (raw.size() <= 80 && raw.find_first_not_of("0123456789abcdefABCDEF-") == std::string::npos)
                entry.id = raw;
        }
        const auto& meta = item.contains("metadata") ? item.at("metadata") : empty;
        entry.cells[Destination] = destination(meta);
        entry.host = field(meta, "host");
        if (entry.host.isEmpty())
            entry.host = field(meta, "sniffHost");
        entry.address = field(meta, "destinationIP");
        if (entry.address.isEmpty() && (entry.host.contains(':') || entry.host.contains('.')))
            entry.address = entry.host; // Validated as a literal IP before offering an IP rule.
        entry.process = field(meta, "process");
        // Show the match key but never a path, URL, or raw headers.
        const auto payload = field(item, "rulePayload");
        static const QRegularExpression safeKey(R"(^[\p{L}\p{M}\p{N}._:-]{1,253}(?:/\d{1,3})?$)");
        if (safeKey.match(payload).hasMatch())
            entry.payload = payload;
        const auto network = field(meta, "network").toUpper();
        entry.cells[Network] = network == "TCP" || network == "UDP" ? network : "—";
        QStringList chain;
        if (auto path = item.find("chains"); path != item.end() && path->is_array()) {
            // Mihomo returns the leaf first. Show the route from selector to leaf.
            for (auto it = path->crbegin(); it != path->crend(); ++it) {
                const auto name = safeText(*it);
                chain << (name.isEmpty() ? QString("已隐藏") : name);
            }
        }
        entry.cells[Route] = chain.isEmpty() ? QString("—") : chain.join(" → ");
        const auto rule = field(item, "rule");
        static const QRegularExpression kind(R"(^[a-zA-Z0-9_-]{1,30}$)");
        entry.cells[Rule] = kind.match(rule).hasMatch() ? rule : "—";
        if (!entry.payload.isEmpty())
            entry.cells[Rule] += " · " + entry.payload;
        entry.upload = amount(item, "upload");
        entry.download = amount(item, "download");
        entry.cells[Upload] = bytes(entry.upload);
        entry.cells[Download] = bytes(entry.download);
        rows.push_back(std::move(entry));
    }
    return rows;
}

class ConnectionModel final : public QAbstractTableModel {
  public:
    using QAbstractTableModel::QAbstractTableModel;
    QList<Entry> rows;
    int rowCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : int(rows.size()); }
    int columnCount(const QModelIndex& parent = {}) const override { return parent.isValid() ? 0 : Fields; }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override {
        static const QStringList titles{"目标", "协议", "代理链", "规则", "上传", "下载"};
        if (orientation == Qt::Horizontal && role == Qt::DisplayRole)
            return titles.value(section);
        return {};
    }
    QVariant data(const QModelIndex& index, int role) const override {
        if (!index.isValid())
            return {};
        const auto& entry = rows.at(index.row());
        const auto& text = entry.cells[index.column()];
        if (role == Qt::DisplayRole)
            return text;
        if (role == Qt::ToolTipRole)
            return text.toHtmlEscaped();
        if (role == Qt::TextAlignmentRole)
            return int(Qt::AlignVCenter | (index.column() >= Upload ? Qt::AlignRight : Qt::AlignLeft));
        if (role == Qt::UserRole) {
            if (index.column() == Upload)
                return entry.upload;
            if (index.column() == Download)
                return entry.download;
            return text;
        }
        return {};
    }
    void replace(QList<Entry> incoming) {
        beginResetModel();
        rows = std::move(incoming);
        endResetModel();
    }
};

struct Update {
    QList<Entry> rows;
    bool read = false, closed = false;
};

class Panel final : public QWidget {
    detail::ConnectionSource source;
    std::unique_ptr<QThreadPool> owned;
    QThreadPool* pool;
    std::shared_ptr<std::atomic_bool> obsolete;
    QTimer timer{this};
    ConnectionModel* model = new ConnectionModel(this);
    QSortFilterProxyModel* filter = new QSortFilterProxyModel(this);
    QTableView* table = new QTableView;
    QStackedLayout* results = new QStackedLayout;
    QLabel* status = label("", "muted");
    QLabel* empty = label("", "muted", true);
    QLabel* summary = label("", "strong");
    QPushButton *refresh, *closeSelected, *details;
    bool busy = false, confirming = false;
    QString state = "正在读取连接…";

    const Entry* selected() const {
        const auto rows = table->selectionModel()->selectedRows();
        if (rows.size() != 1)
            return nullptr;
        const auto row = filter->mapToSource(rows.first()).row();
        return row >= 0 && row < model->rowCount() ? &model->rows.at(row) : nullptr;
    }
    void actions() {
        const auto* entry = selected();
        refresh->setEnabled(!busy && !confirming);
        closeSelected->setEnabled(!busy && !confirming && entry && !entry->id.empty());
        details->setEnabled(!busy && !confirming && entry);
    }
    void updateSummary() {
        const int count = filter->rowCount();
        summary->setText(count == model->rowCount() ? QString("活跃连接  %1").arg(count)
                                                    : QString("匹配  %1 / %2").arg(count).arg(model->rowCount()));
        empty->setText(!state.isEmpty()    ? state
                       : model->rowCount() ? "没有匹配的连接"
                                           : "暂无活跃连接，应用通过 MaoLink 访问网络后会出现在这里。");
        results->setCurrentIndex(count > 0 ? 0 : 1);
        actions();
    }
    void replace(QList<Entry> rows) {
        if (rows == model->rows) {
            updateSummary();
            return;
        }
        const auto* old = selected();
        const std::string id = old ? old->id : std::string{};
        const auto scroll = table->verticalScrollBar()->value();
        model->replace(std::move(rows));
        if (!id.empty()) {
            for (int i = 0; i < model->rowCount(); ++i) {
                if (model->rows.at(i).id != id)
                    continue;
                const auto index = filter->mapFromSource(model->index(i, 0));
                if (index.isValid())
                    table->selectRow(index.row());
                break;
            }
        }
        table->verticalScrollBar()->setValue(scroll);
        updateSummary();
    }

    void request(std::string id = {}, bool allowCached = false) {
        if (busy || confirming || !isVisible())
            return;
        if (!source.running()) {
            state = "内核尚未启动，请先在连接概览启动内核。";
            status->clear();
            replace({});
            return;
        }
        busy = true;
        actions();
        const bool closing = !id.empty();
        if (closing)
            status->setText("正在关闭所选连接…");
        const auto cancelled = std::make_shared<std::atomic_bool>(false);
        obsolete = cancelled;
        auto watcher = new QFutureWatcher<Update>(this);
        connect(watcher, &QFutureWatcher<Update>::finished, this, [this, watcher, closing, cancelled] {
            watcher->deleteLater();
            if (cancelled->load())
                return;
            auto update = watcher->result();
            busy = false;
            obsolete.reset();
            state = update.read ? QString{} : QString("未能读取连接，请确认内核状态后刷新。");
            if (closing)
                status->setText(update.closed ? "已关闭所选连接" : "连接可能已结束，未能关闭");
            else if (update.read)
                status->setText("每 2 秒刷新  ·  " + QTime::currentTime().toString("HH:mm:ss"));
            else
                status->clear();
            replace(std::move(update.rows));
        });
        watcher->setFuture(QtConcurrent::run(pool, [ops = source, id = std::move(id), cancelled, allowCached] {
            Update result;
            if (!id.empty()) {
                try {
                    ops.close(id);
                    result.closed = true;
                } catch (...) {
                    // The peer may already have closed it. Never retry against another row.
                }
            }
            try {
                if (!cancelled->load()) {
                    const auto snapshot = ops.list(allowCached && id.empty());
                    if (snapshot && !cancelled->load()) {
                        result.rows = project(*snapshot);
                        result.read = true;
                    }
                }
            } catch (...) {
                // Do not surface raw error text or leave actionable stale entries on screen.
            }
            return result;
        }));
    }
    void inspect() {
        const auto* item = selected();
        if (!item || confirming || busy)
            return;
        confirming = true;
        actions();
        auto* dialog = new QDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowTitle("连接详情");
        dialog->resize(470, 340);
        auto* body = column(dialog, 12, 20, 16);
        auto detail = [body](const QString& title, const QString& text) {
            auto* value = label("", "muted", true);
            value->setTextFormat(Qt::PlainText);
            value->setText(title + "    " + text);
            value->setTextInteractionFlags(Qt::TextSelectableByMouse);
            body->addWidget(value);
        };
        detail("目标", item->cells[Destination] + "  ·  " + item->cells[Network]);
        detail("命中规则", item->cells[Rule]);
        detail("代理链", item->cells[Route]);
        body->addWidget(rule());
        body->addWidget(label("从此连接创建规则", "strong"));
        auto* match = new QComboBox;
        match->setObjectName("connectionRuleMatch");
        match->setAccessibleName("匹配范围");
        match->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        auto addMatch = [&](const char* type, const QString& title, const QString& text) {
            if (text.isEmpty())
                return;
            try {
                const Json entry = {{"type", type}, {"value", text.toStdString()}, {"target", "PROXY"}};
                const auto normalized = ml::normalizePolicy({{"rules", Json::array({entry})}});
                const auto raw = normalized.at("rules").at(0).at("value").get<std::string>();
                const auto value = QString::fromStdString(raw);
                match->addItem(title + " · " + value, QStringList{type, value});
            } catch (const std::runtime_error&) {
                // A partially populated metadata row may only have one usable match.
            }
        };
        static const QRegularExpression numeric(R"(^[0-9.]+$)");
        if (!numeric.match(item->host).hasMatch() && !item->host.contains(':')) {
            addMatch("DOMAIN", "完整域名", item->host);
            addMatch("DOMAIN-SUFFIX", "域名及子域名", item->host);
        }
        if (!item->address.contains('/'))
            addMatch("IP-CIDR", "单个 IP", item->address);
        if (!item->process.contains('/') && item->process.endsWith(".exe", Qt::CaseInsensitive))
            addMatch("PROCESS-NAME", "程序名", item->process);
        body->addWidget(match);
        auto* target = new QComboBox;
        target->setObjectName("connectionRuleTarget");
        target->setAccessibleName("分流目标");
        target->addItem("代理", "PROXY");
        target->addItem("直连", "DIRECT");
        target->addItem("拒绝", "REJECT");
        target->addItem("落地代理", "LANDING");
        body->addWidget(target);
        body->addWidget(label(match->count() ? "将加入自定义规则首位，仅在规则模式生效。"
                                             : "此连接没有可用的域名、IP 或程序名。", "muted", true));
        auto* bar = row();
        body->addLayout(bar);
        bar->addStretch();
        bar->addWidget(button("返回", [dialog] { dialog->reject(); }, "text"));
        auto* add = button("添加规则", [dialog] { dialog->accept(); }, "primary", "Plus", "connectionRuleAdd");
        add->setEnabled(match->count() && bool(source.createRule));
        bar->addWidget(add);
        connect(dialog, &QDialog::finished, this, [this,match,target](int result) {
            confirming = false;
            actions();
            const auto pair = match->currentData().toStringList();
            if (result == QDialog::Accepted && source.createRule && pair.size() == 2) {
                auto submit = source.createRule;
                submit({{"type", pair[0].toStdString()}, {"value", pair[1].toStdString()},
                        {"target", target->currentData().toString().toStdString()}, {"enabled", true}});
            }
        });
        dialog->open();
    }
    void confirmClose() {
        const auto* item = selected();
        if (!item || item->id.empty() || confirming || busy)
            return;
        confirming = true;
        actions();
        auto prompt = new QMessageBox(QMessageBox::Question, "关闭所选连接", "",
                                      QMessageBox::Ok | QMessageBox::Cancel, this);
        prompt->setAttribute(Qt::WA_DeleteOnClose);
        prompt->setTextFormat(Qt::PlainText);
        prompt->setText("关闭到 " + item->cells[Destination] + " 的这条连接？\n应用可能会自动重新连接。");
        prompt->button(QMessageBox::Ok)->setText("关闭连接");
        prompt->button(QMessageBox::Cancel)->setText("取消");
        prompt->setDefaultButton(QMessageBox::Cancel);
        connect(prompt, &QMessageBox::finished, this, [this, id = item->id](int result) {
            confirming = false;
            actions();
            if (result == QMessageBox::Ok)
                request(id);
        });
        prompt->open();
    }
    void showEvent(QShowEvent* event) override {
        QWidget::showEvent(event);
        timer.start();
        request();
    }
    void hideEvent(QHideEvent* event) override {
        timer.stop();
        // A later show starts a fresh request. An old reply must not overwrite it.
        if (obsolete)
            obsolete->store(true);
        busy = false;
        QWidget::hideEvent(event);
    }

  public:
    Panel(detail::ConnectionSource ops, QThreadPool* workers) : source(std::move(ops)), pool(workers) {
        setObjectName("connectionPanel");
        if (!pool) {
            owned = std::make_unique<QThreadPool>();
            owned->setMaxThreadCount(1);
            pool = owned.get();
        }
        timer.setObjectName("connectionPoll");
        timer.setInterval(2000);
        connect(&timer, &QTimer::timeout, this, [this] { request({}, true); });
        auto outer = column(this);
        auto card = surface();
        outer->addWidget(card);
        auto content = column(card, 12, 16, 16);
        auto header = row();
        content->addLayout(header);
        header->addWidget(summary);
        header->addStretch();
        status->setObjectName("connectionStatus");
        header->addWidget(status);
        refresh = button("刷新", [this] { request(); }, "text", "RefreshCw", "refreshConnections");
        header->addWidget(refresh);
        auto tools = row();
        content->addLayout(tools);
        auto search = input("搜索域名、IP、协议、节点或规则", "Search");
        search->setObjectName("connectionSearch");
        search->setClearButtonEnabled(true);
        tools->addWidget(search, 1);
        details = button("详情与分流", [this] { inspect(); }, "subtle", "ListFilter", "connectionDetails");
        tools->addWidget(details);
        closeSelected = button("关闭所选连接", [this] { confirmClose(); }, "subtle", "X", "closeConnection");
        tools->addWidget(closeSelected);

        filter->setSourceModel(model);
        filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
        filter->setSortCaseSensitivity(Qt::CaseInsensitive);
        filter->setFilterKeyColumn(-1);
        filter->setSortRole(Qt::UserRole);
        table->setObjectName("connectionTable");
        table->setModel(filter);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setShowGrid(false);
        table->setAlternatingRowColors(true);
        table->setWordWrap(false);
        table->setFrameStyle(QFrame::NoFrame);
        table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->setMinimumHeight(180);
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(37);
        auto h = table->horizontalHeader();
        h->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        h->setMinimumSectionSize(48);
        h->setSectionResizeMode(Destination, QHeaderView::Stretch);
        h->setSectionResizeMode(Route, QHeaderView::Stretch);
        h->resizeSection(Network, 58);
        h->resizeSection(Rule, 102);
        h->resizeSection(Upload, 84);
        h->resizeSection(Download, 84);
        table->setSortingEnabled(true);
        table->sortByColumn(Download, Qt::DescendingOrder);
        table->setStyleSheet("QTableView { font-size:13px; background:palette(base); "
                             "alternate-background-color:palette(alternate-base); "
                             "selection-background-color:#6555ed; selection-color:white; }"
                             "QTableView::item { padding:0 4px; }"
                             "QHeaderView::section { background:palette(alternate-base); border:none; "
                             "font-size:12px; padding:8px 4px; }");
        content->addLayout(results, 1);
        results->addWidget(table);
        empty->setAlignment(Qt::AlignCenter);
        empty->setObjectName("connectionEmpty");
        empty->setMinimumHeight(180);
        results->addWidget(empty);
        content->addWidget(label("仅显示当前内核的连接。上传和下载为每条连接的累计流量。", "muted", true));
        connect(search, &QLineEdit::textChanged, this, [this](const QString& term) {
            filter->setFilterFixedString(term.trimmed());
            updateSummary();
        });
        connect(table->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { actions(); });
        connect(table, &QTableView::doubleClicked, this, [this] { inspect(); });
        updateSummary();
    }
    ~Panel() override {
        timer.stop();
        if (!owned && obsolete)
            obsolete->store(true);
    }
};
} // namespace

QWidget* detail::connectionPanel(ConnectionSource source, QThreadPool* workers) {
    return new Panel(std::move(source), workers);
}

QWidget* connections(ml::Engine& engine, QThreadPool* workers, RuleCreator createRule) {
    return detail::connectionPanel({[&engine] { return engine.running(); },
                                    [&engine](bool cached) { return engine.activeConnections(cached); },
                                    [&engine](const std::string& id) { engine.closeConnection(id); },
                                    std::move(createRule)},
                                   workers);
}
} // namespace ui
