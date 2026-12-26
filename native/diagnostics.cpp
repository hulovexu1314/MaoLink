#include "window.hpp"
#include "preferences.hpp"
#include "service_mode.hpp"

using namespace ui;
namespace {
const QStringList levels{"DEBUG", "INFO", "WARN", "ERROR"};
int severity(const QString& line) {
    // Messages can contain arbitrary content. Only the app-generated prefix is metadata.
    const auto start = line.indexOf('[');
    return levels.indexOf(line.mid(start + 1, line.indexOf(']') - start - 1));
}
QString category(const QString& text) {
    // Export fixed event codes only. A regex scrubber cannot reliably recognize provider secrets.
    const auto s = text.section("] ", 1);
    if (s.startsWith("已连接"))
        return "connected";
    if (s.startsWith("内核启动失败"))
        return "core_start_failed";
    if (s.startsWith("内核已停止"))
        return "core_stopped";
    if (s.startsWith("内核意外退出"))
        return "core_exited";
    if (s.startsWith("恢复系统代理失败"))
        return "proxy_restore_failed";
    if (s.contains("测速") || s.contains("优选"))
        return "latency";
    if (s.contains("订阅"))
        return "subscription";
    if (s.contains("同步"))
        return "sync";
    if (s.contains("更新"))
        return "update";
    if (s.contains("节点"))
        return "selection";
    if (s.contains("保存"))
        return "storage";
    if (s.contains("开机"))
        return "startup";
    if (s.contains("内核"))
        return "core";
    return "application";
}
} // namespace

void Window::log(QString message, Level level) {
    if (static_cast<int>(level) < runtime.level)
        return;
    message.replace('\n', ' ').replace('\r', ' ');
    logs.prepend(QTime::currentTime().toString("HH:mm:ss") + " [" + levels.at(static_cast<int>(level)) + "] " +
                 message.left(600));
    if (logs.size() > 250)
        logs.removeLast();
    if (page == Logs && logView)
        refreshLogs();
}

QByteArray Window::diagnostics() const {
    const bool service = !network && ml::serviceMode::enabled();
    const auto image = chosenCore().isConcord() ? ml::images::concord : ml::images::mihomo;
    const auto udp = engine.udpEndpoints();
    const auto count = [](int n) { return n < 0 ? QStringLiteral("n/a") : QString::number(n); };
    QStringList result{
        "MaoLink " + QCoreApplication::applicationVersion() + " / Windows x64",
        QDateTime::currentDateTimeUtc().toString(Qt::ISODate),
        "Qt " + QString(qVersion()),
        "OS " + QOperatingSystemVersion::current().name() + " " + QSysInfo::productVersion(),
        "Core " + coreName() + " / " + QString::fromWCharArray(image),
        QString("Core UDP endpoints (including listeners) / IPv4 %1 / IPv6 %2")
            .arg(count(udp.ipv4), count(udp.ipv6)),
        service ? "Runtime service" : "Runtime user",
        "Route " + route + " / " + effectiveMode(),
        QString("Direct fallback %1 / guard %2")
            .arg(runtime.allowDirectFallback)
            .arg(guardConfirmed ? "active"
                 : guardPending ? "unverified"
                                : "inactive"),
        QString("Running %1 / connected %2 / local port %3").arg(running).arg(connected()).arg(port),
        QString("Nodes %1 / groups %2 / skipped %3").arg(data.files.count).arg(groups.size()).arg(data.skipped),
        QString("DNS override %1 / IPv6 %2 / parallel tests %3")
            .arg(runtime.dnsOverride)
            .arg(runtime.ipv6)
            .arg(probeLimit),
        QString("Policy enabled %1 / landing enabled %2")
            .arg(policy.value("rulesEnabled", false))
            .arg(policy.value("landingEnabled", false)),
        "Log threshold " + levels.value(runtime.level, "SILENT"),
        "",
        "Event categories (newest first)"};
    for (const auto& entry : logs) {
        const auto time = QTime::fromString(entry.left(8), "HH:mm:ss");
        const int type = severity(entry);
        if (time.isValid() && type >= 0)
            result.append(time.toString("HH:mm:ss") + " " + levels.at(type) + " " + category(entry));
    }
    return (result.join("\r\n") + "\r\n").toUtf8();
}

void Window::refreshLogs() {
    if (!logView || !logFilter)
        return;
    QStringList filtered;
    for (const auto& line : logs)
        if (severity(line) >= qMax(logFilter->currentIndex(), developerOptions ? 0 : 1))
            filtered << line;
    const int position = logView->verticalScrollBar()->value();
    logView->setPlainText(filtered.join("\n\n"));
    logView->verticalScrollBar()->setValue(position);
}

void Window::logPage(QVBoxLayout* body) {
    auto* panel = surface();
    body->addWidget(panel, 1);
    auto* v = column(panel, 10, 14, 12);
    auto* controls = row();
    v->addLayout(controls);
    if (developerOptions) {
        auto* levelLabel = label("记录级别", "strong");
        bindCaption(levelLabel);
        controls->addWidget(levelLabel);
        auto* threshold = new QComboBox;
        threshold->setObjectName("logThreshold");
        threshold->addItems({"调试", "信息", "警告", "错误", "静默"});
        threshold->setCurrentIndex(runtime.level);
        threshold->setAccessibleName("记录级别");
        controls->addWidget(threshold);
        connect(threshold, &QComboBox::currentIndexChanged, threshold, [this, threshold](int level) {
            auto next = runtime;
            next.level = level;
            if (!storeRuntime(next)) {
                QSignalBlocker guard(threshold);
                threshold->setCurrentIndex(runtime.level);
                return;
            }
            log("应用诊断日志已开启", Level::Debug);
            notify("已保存日志级别");
        });
    }
    controls->addStretch();
    controls->addWidget(button(
        "清空日志",
        [this] {
            logs.clear();
            refreshLogs();
        },
        "text", "Trash2", "clearLogs"));
    if (developerOptions) {
        controls->addWidget(button(
            "导出诊断日志",
            [this] {
                const auto suggested = QDir::home().filePath(
                    "MaoLink-diagnostics-" + QDateTime::currentDateTime().toString("yyyyMMdd-hhmmss") + ".txt");
                const auto path = QFileDialog::getSaveFileName(this, "另存为新文件", suggested, "文本文件 (*.txt)",
                                                               nullptr, QFileDialog::DontConfirmOverwrite);
                if (path.isEmpty())
                    return;
                QFile target(path);
                if (!target.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                    notify("无法创建诊断文件，请选择一个未使用的文件名");
                    return;
                }
                const auto report = diagnostics();
                if (target.write(report) != report.size() || !target.flush()) {
                    target.remove();
                    notify("诊断文件写入失败");
                    return;
                }
                target.close();
                notify("诊断日志已导出");
            },
            "primary", "ArrowDownToLine", "exportDiagnostics"));
        v->addWidget(label("记录本次运行的最近 250 条应用事件。级别立即生效，内核级别在下次启动时生效。"
                           "导出仅含版本、运行状态、计数和事件类别，不含原始消息、订阅地址、账号、节点或访问记录。",
                           "muted", true));
    } else {
        v->addWidget(label("显示本次运行的最近 250 条事件。可在设置管理的开发者选项中开启日志级别和诊断导出。", "muted", true));
    }
    auto* filters = row();
    v->addLayout(filters);
    filters->addWidget(label("显示", "muted"));
    logFilter = new QComboBox;
    logFilter->setObjectName("logFilter");
    logFilter->addItems({"全部记录", "信息及以上", "警告及以上", "仅错误"});
    filters->addWidget(logFilter);
    filters->addStretch();
    logView = new QPlainTextEdit;
    logView->setObjectName("logView");
    logView->setReadOnly(true);
    logView->setPlaceholderText("当前筛选下没有日志");
    logView->setMinimumHeight(175);
    v->addWidget(logView, 1);
    connect(logFilter, &QComboBox::currentIndexChanged, logView, [this] { refreshLogs(); });
    refreshLogs();
}
