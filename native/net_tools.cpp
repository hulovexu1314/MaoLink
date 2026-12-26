#include "loopback_port.hpp"
#include "net_tools.hpp"
#include "service_probe.hpp"
#include "platform.hpp"
#include "preferences.hpp"
#include "widgets.hpp"
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <memory>
#include <utility>
#include <windows.h>
#include <winhttp.h>

namespace ui {
namespace netdetail {
QString websiteHost(QString input) {
    input = input.trimmed().toLower();
    if (input.startsWith("https://"))
        input.remove(0, 8);
    if (input.endsWith('/'))
        input.chop(1);
    // Only accept bare hosts. Never save URL parameters or send them to a probe target.
    static const QRegularExpression names(R"(^[\p{L}\p{M}\p{N}.-]+$)");
    static const QRegularExpression domain(
        R"(^(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+(?:[a-z]{2,63}|xn--[a-z0-9-]{1,58}[a-z0-9])$)");
    if (input.size() > 253 || !names.match(input).hasMatch())
        return {};
    const auto ascii = QString::fromLatin1(QUrl::toAce(input));
    if (ascii.size() > 253 || !domain.match(ascii).hasMatch() || ascii.endsWith(".localhost") ||
        ascii.endsWith(".local") || ascii.endsWith(".internal") || ascii.endsWith(".lan") ||
        ascii.endsWith(".home.arpa"))
        return {};
    return ascii;
}

Location parseLocation(const QByteArray& response) {
    if (response.size() > 16384)
        return {};
    const auto obj = QJsonDocument::fromJson(response).object();
    if (obj.value("error").toBool() || !obj.value("success").toBool(true))
        return {};
    auto clean = [](const QJsonValue& v) {
        const auto s = v.toString().trimmed();
        static const QRegularExpression unwanted(R"([\p{C}<>@?#=\\]|://)");
        return s.size() <= 100 && !s.contains(unwanted) ? s : QString{};
    };
    const auto ip = clean(obj.value("ip"));
    if (ip.contains(':')) {
        static const QRegularExpression valid(R"(^[a-fA-F0-9:.]{2,45}$)");
        if (!valid.match(ip).hasMatch() || !QUrl("https://[" + ip + "]/", QUrl::StrictMode).isValid())
            return {};
    } else {
        const auto parts = ip.split('.');
        if (parts.size() != 4)
            return {};
        for (const auto& part : parts) {
            bool ok = false;
            const auto value = part.toUInt(&ok);
            if (!ok || value > 255 || part != QString::number(value))
                return {};
        }
    }
    QStringList area{clean(obj.value("country_name")), clean(obj.value("country")), clean(obj.value("region")),
                     clean(obj.value("city"))};
    if (!area.first().isEmpty())
        area.removeAt(1); // ipapi.co also returns a two-letter country code.
    area.removeAll(QString());
    area.removeDuplicates();
    auto isp = clean(obj.value("connection").toObject().value("isp"));
    for (const auto* key : {"isp", "org", "organization"})
        if (isp.isEmpty())
            isp = clean(obj.value(key));
    return {ip, area.join(" · "), isp};
}
} // namespace netdetail

namespace {
struct Site {
    QString title, host;
    int category;
};
const QList<Site>& presets() {
    static const QList<Site> list{{"百度", "www.baidu.com", 1},
                                  {"必应中国", "cn.bing.com", 1},
                                  {"腾讯", "www.qq.com", 1},
                                  {"微信", "weixin.qq.com", 1},
                                  {"哔哩哔哩", "www.bilibili.com", 1},
                                  {"抖音", "www.douyin.com", 1},
                                  {"微博", "weibo.com", 1},
                                  {"小红书", "www.xiaohongshu.com", 1},
                                  {"知乎", "www.zhihu.com", 1},
                                  {"网易", "www.163.com", 1},
                                  {"淘宝", "www.taobao.com", 1},
                                  {"京东", "www.jd.com", 1},
                                  {"爱奇艺", "www.iqiyi.com", 1},
                                  {"腾讯视频", "v.qq.com", 1},
                                  {"阿里云", "www.aliyun.com", 1},
                                  {"Gitee", "gitee.com", 1},
                                  {"Google", "www.google.com", 2},
                                  {"YouTube", "www.youtube.com", 2},
                                  {"GitHub", "github.com", 2},
                                  {"ChatGPT", "chatgpt.com", 2},
                                  {"Claude", "claude.ai", 2},
                                  {"Gemini", "gemini.google.com", 2},
                                  {"Microsoft", "www.microsoft.com", 2},
                                  {"Apple", "www.apple.com", 2},
                                  {"Cloudflare", "www.cloudflare.com", 2},
                                  {"维基百科", "www.wikipedia.org", 2},
                                  {"Telegram", "telegram.org", 2},
                                  {"Discord", "discord.com", 2},
                                  {"X", "x.com", 2},
                                  {"Instagram", "www.instagram.com", 2},
                                  {"Facebook", "www.facebook.com", 2},
                                  {"Reddit", "www.reddit.com", 2},
                                  {"Netflix", "www.netflix.com", 2},
                                  {"Spotify", "www.spotify.com", 2},
                                  {"TikTok", "www.tiktok.com", 2},
                                  {"Steam", "store.steampowered.com", 2}};
    return list;
}

struct Probe {
    int index;
    QString host, path; // Only predefined IP providers and service checks have a GET path.
    int proxyPort;
    int target = -1;
};
struct Result {
    int status = 0, elapsed = 0;
    QString error;
    netdetail::Location location;
    QString verdict;
};
struct Attempt {
    std::atomic_bool stopped{false};
    // Zero while waiting for a worker. Only work on the wire consumes the time budget.
    std::atomic<ULONGLONG> deadline{0};
};
using Stop = std::shared_ptr<Attempt>;
Result failure(QString error) {
    Result r;
    r.error = std::move(error);
    return r;
}

struct Http {
    HINTERNET handle;
    explicit Http(HINTERNET h) : handle(h) {}
    Http(const Http&) = delete;
    Http& operator=(const Http&) = delete;
    ~Http() {
        if (handle)
            WinHttpCloseHandle(handle);
    }
};

Result fetch(const Probe& task, int timeout, const Stop& stopped) {
    QElapsedTimer clock;
    clock.start();
    const auto left = [&] { return std::max(0, timeout - int(clock.elapsed())); };
    const auto expired = [&] { return stopped->stopped.load() || left() == 0; };
    auto failed = [&]() -> Result {
        const auto code = GetLastError();
        if (expired() || code == ERROR_WINHTTP_TIMEOUT)
            return failure("超时");
        switch (code) {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
            return failure("解析失败");
        case ERROR_WINHTTP_SECURE_FAILURE:
            return failure("TLS 校验失败");
        case ERROR_WINHTTP_CANNOT_CONNECT:
            return failure("无法连接");
        case ERROR_WINHTTP_CONNECTION_ERROR:
            return failure("连接中断");
        default:
            return failure("请求失败");
        }
    };
    if (expired())
        return failure("已取消");
    const auto proxy = L"127.0.0.1:" + std::to_wstring(task.proxyPort);
    Http session(WinHttpOpen(L"MaoLink",
                             task.proxyPort ? WINHTTP_ACCESS_TYPE_NAMED_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                             task.proxyPort ? proxy.c_str() : WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    DWORD attempts = 1;
    if (!session.handle ||
        !WinHttpSetOption(session.handle, WINHTTP_OPTION_CONNECT_RETRIES, &attempts, sizeof(attempts)) ||
        !WinHttpSetTimeouts(session.handle, timeout, timeout, timeout, timeout))
        return failed();
    Http connection(
        WinHttpConnect(session.handle, task.host.toStdWString().c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!connection.handle)
        return failed();
    const bool get = !task.path.isEmpty();
    Http req(WinHttpOpenRequest(connection.handle, get ? L"GET" : L"HEAD",
                                get ? task.path.toStdWString().c_str() : L"/", nullptr, WINHTTP_NO_REFERER,
                                WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH));
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    const auto receiveBudget = [&] {
        DWORD ms = DWORD(left());
        return !stopped->stopped.load() && ms > 0 &&
               WinHttpSetOption(req.handle, WINHTTP_OPTION_RECEIVE_TIMEOUT, &ms, sizeof(ms));
    };
    DWORD autoLogon = WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH;
    if (!req.handle || !WinHttpSetOption(req.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable)) ||
        !WinHttpSetOption(req.handle, WINHTTP_OPTION_AUTOLOGON_POLICY, &autoLogon, sizeof(autoLogon)) ||
        expired() ||
        !WinHttpSendRequest(req.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !receiveBudget() || !WinHttpReceiveResponse(req.handle, nullptr))
        return failed();
    DWORD code = 0, size = sizeof(code);
    if (!WinHttpQueryHeaders(req.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &code, &size, WINHTTP_NO_HEADER_INDEX))
        return failed();
    Result result;
    result.status = int(code);
    if (task.target >= 0) {
        QByteArray sample, redirect;
        if (code >= 300 && code < 400) {
            wchar_t dest[2048]{};
            DWORD length = sizeof(dest);
            if (WinHttpQueryHeaders(req.handle, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                    dest, &length, WINHTTP_NO_HEADER_INDEX))
                redirect = QString::fromWCharArray(dest).toUtf8();
        } else if (task.target < ml::probe::serviceCount && (code == 200 || code == 403)) {
            while (sample.size() < ml::probe::limit) {
                char chunk[4096];
                DWORD count = 0;
                auto leftToRead = std::min<DWORD>(sizeof(chunk), DWORD(ml::probe::limit - sample.size()));
                if (!receiveBudget() || !WinHttpReadData(req.handle, chunk, leftToRead, &count))
                    return failed();
                if (!count)
                    break;
                sample.append(chunk, count);
            }
        }
        result.verdict = ml::probe::verdict(task.target, int(code), sample, redirect);
    } else if (get) {
        if (code != 200)
            return failure(code == 429 ? "请求过多" : QString("HTTP %1").arg(code));
        QByteArray body;
        for (;;) {
            char chunk[4096];
            DWORD count = 0;
            if (!receiveBudget() || !WinHttpReadData(req.handle, chunk, sizeof(chunk), &count))
                return failed();
            if (!count)
                break;
            if (body.size() + count > 16384)
                return failure("响应过大");
            body.append(chunk, count);
        }
        result.location = netdetail::parseLocation(body);
        if (result.location.ip.isEmpty())
            return failure("无有效 IP");
    }
    result.elapsed = std::max(1, int(clock.elapsed()));
    return expired() ? failure("超时") : result;
}

// No worker holds a widget or an engine reference. A short-lived page can disappear
// immediately while an in-flight WinHTTP operation finishes within its timeout.
QThreadPool* probePool(bool ip) {
    struct Pool : QThreadPool {
        explicit Pool(int limit) { setMaxThreadCount(limit); }
    };
    // Keep both IP paths available even while previously cancelled DNS calls unwind.
    static Pool sites(5), addresses(2);
    return ip ? &addresses : &sites;
}
Result fixture(const Probe& task) {
    if (task.host == "slow.invalid")
        QThread::msleep(300); // A synchronous operation outliving the offline deadline.
    if (task.host == "timeout.invalid")
        return failure("超时");
    Result r;
    r.status = task.host == "restricted.invalid" ? 403 : 200;
    r.elapsed = task.proxyPort ? 62 : 24;
    if (task.target >= 0) {
        r.status = task.target >= ml::probe::serviceCount ? 204 : task.target == 1 ? 403 : 200;
        r.verdict = ml::probe::verdict(task.target, r.status, QByteArray("<html>") +
                                      ml::probe::targets.at(task.target).marker, {});
        return r;
    }
    if (!task.path.isEmpty())
        r.location = netdetail::parseLocation(
            task.proxyPort
                ? R"({"ip":"2001:db8::1","country":"示例地区","city":"示例城市","connection":{"isp":"Example ISP"}})"
                : R"({"ip":"192.0.2.1","country_name":"示例地区","org":"Example Net"})");
    return r;
}

class Batch final : public QObject {
    QList<Probe> queue;
    QHash<int, Stop> active;
    // Timeouts and cancellation retire UI results immediately. The actual WinHTTP
    // call keeps its slot until the worker returns, even across repeated starts.
    int outstanding = 0, limit = 1, timeout = 5000;
    const bool offline;

    void pump() {
        while (!queue.isEmpty() && outstanding < limit) {
            const Probe job = queue.takeFirst();
            auto stop = std::make_shared<Attempt>();
            ++outstanding;
            active.insert(job.index, stop);
            started(job);
            auto complete = [this, job, stop](const Result& value) {
                if (stop->stopped.exchange(true))
                    return;
                active.remove(job.index);
                finished(job, value);
            };
            auto* watcher = new QFutureWatcher<Result>(this);
            auto* deadline = new QTimer(watcher);
            deadline->setSingleShot(true);
            deadline->setTimerType(Qt::PreciseTimer);
            connect(deadline, &QTimer::timeout, this, [deadline, watcher, complete, stop] {
                if (stop->stopped.load() || watcher->isFinished())
                    return;
                const auto end = stop->deadline.load();
                const auto now = GetTickCount64();
                if (!end || now < end) {
                    deadline->start(end ? int(end - now) : 100);
                    return;
                }
                complete(failure("超时"));
            });
            deadline->start(timeout);
            connect(watcher, &QFutureWatcher<Result>::finished, this, [this, watcher, complete] {
                watcher->deleteLater();
                --outstanding;
                complete(watcher->result());
                pump();
            });
            auto pool = probePool(!job.path.isEmpty() && job.target < 0);
            watcher->setFuture(QtConcurrent::run(pool, [job, stop, ms = timeout, mock = offline] {
                if (stop->stopped.load())
                    return failure("已取消");
                stop->deadline.store(GetTickCount64() + ms);
                try {
                    return mock ? fixture(job) : fetch(job, ms, stop);
                } catch (...) {
                    return failure("请求失败");
                }
            }));
        }
    }

  public:
    explicit Batch(bool mock) : offline(mock) {}
    ~Batch() override { cancel(); }
    std::function<void(const Probe&)> started = [](const Probe&) {};
    std::function<void(const Probe&, const Result&)> finished;
    bool busy() const { return !active.isEmpty() || !queue.isEmpty(); }
    void start(QList<Probe> list, int count, int ms) {
        if (list.isEmpty() || busy())
            return;
        const bool ip = !list.first().path.isEmpty() && list.first().target < 0;
        queue = std::move(list);
        limit = std::clamp(count, 1, ip ? 2 : 5);
        probePool(ip)->setMaxThreadCount(limit);
        timeout = offline ? 50 : ms;
        pump();
    }
    QList<int> cancel() {
        auto remaining = active.keys();
        for (const auto& stop : std::as_const(active))
            stop->stopped.store(true);
        active.clear();
        for (const auto& job : std::as_const(queue))
            remaining.append(job.index);
        queue.clear();
        return remaining;
    }
};

QComboBox* options(QBoxLayout* layout, QString name, QString title, QStringList choices, int width) {
    auto box = new QComboBox;
    box->setObjectName(name);
    box->setAccessibleName(title);
    box->setToolTip(title);
    box->addItems(choices);
    box->setFixedWidth(width);
    layout->addWidget(box);
    return box;
}
QVBoxLayout* section(QBoxLayout* outer) {
    auto box = surface();
    outer->addWidget(box);
    return column(box, 8, 14, 12);
}

class Tools final : public QWidget {
    const int port;
    const bool running, offline;
    Batch ipJobs, tests, checks;
    const std::function<CheckState()> snapshot;
    QPushButton *diagnose, *inspect;
    QLabel *report, *checkSummary;
    QList<QLabel*> results;
    int passed = 0, attempted = 0;
    CheckState checkedRoute{};
    QTimer routeWatch;
    bool localCheck = false;
    QTimer repeat;
    QComboBox *provider, *ipPath, *interval, *category, *path, *parallel, *timeout;
    QPushButton *refresh, *one, *all, *add, *remove;
    QLineEdit* custom;
    QTableWidget* table;
    QLabel *summary, *ipText[2], *ipDetail[2];
    QPushButton* copyIp[2];
    QList<Site> sites = presets();
    int total = 0, completed = 0, replies = 0;
    enum Column { Name, Host, Route, State, Duration, Count };

    void stopChecks() {
        for (int i : checks.cancel())
            results[i]->setText("已取消");
        checkSummary->setText("已停止检测");
        controls(false);
    }
    void controls(bool locked) {
        diagnose->setText(locked && localCheck ? "停止诊断" : "一键诊断");
        inspect->setText(locked && !localCheck ? "停止检测" : "检测全部服务");
        diagnose->setEnabled(!locked || localCheck);
        inspect->setEnabled(!locked || !localCheck);
    }
    QString localReport(const CheckState& s) const {
        QStringList lines;
        lines << (s.configured ? "当前配置已载入" : "请先导入有效订阅");
        lines << (s.connected ? (s.alive ? "内核运行中" : "内核无响应，请重连")
                              : s.alive ? "内核仅预热，尚未连接" : "尚未连接");
        lines << (s.protectedNow ? "网络保护已确认" : s.guardPending ? "网络保护状态待核实"
                     : s.strict ? "严格保护未就绪" : "允许直连回退");
        if (!offline && !s.alive && !s.connected) {
            try {
                ml::LoopbackPort tcp(SOCK_STREAM, port);
                ml::LoopbackPort udp(SOCK_DGRAM, s.concord ? 0 : port);
                lines << (!tcp.port() ? "TCP 端口被占用或不可用，请更换端口"
                           : !s.concord && !udp.port() ? "UDP 端口被占用或不可用，请更换端口"
                           : s.concord ? "本地 TCP 端口可用" : "本地 TCP / UDP 端口可用");
            } catch (...) {
                lines << "无法核对本地端口";
            }
        }
        if (!offline && s.connected && s.systemProxy) {
            try {
                lines << (local::systemProxyMatches(port) ? "Windows 系统代理指向本机端口"
                                                          : "Windows 代理已发生变化，请核对系统设置");
            } catch (...) {
                lines << "无法读取系统代理设置";
            }
        }
        return lines.join("   ·   ");
    }
    void invalidateChecks() {
        routeWatch.stop();
        stopChecks();
        for (auto* result : results)
            result->setText("—");
        report->setText("连接或路由已变化，请重新诊断。");
        checkSummary->setText("线路已变化，请重新检测。");
    }
    void beginChecks(bool diagnostic, int chosen = -1) {
        if (checks.busy()) {
            if (chosen < 0)
                stopChecks();
            return;
        }
        const auto state = snapshot();
        if (routeWatch.isActive() && !checkedRoute.sameRoute(state))
            invalidateChecks();
        checkedRoute = state;
        routeWatch.start(500);
        if (diagnostic) {
            report->setText(localReport(state));
            for (int i = ml::probe::serviceCount; i < results.size(); ++i)
                results[i]->setText("—");
        }
        if (!offline && (!running || !state.connected || !state.alive ||
                         (state.strict && !state.protectedNow))) {
            checkSummary->setText("未发送外部请求。请先建立连接，并确认所需的网络保护。");
            return;
        }
        localCheck = diagnostic;
        passed = attempted = 0;
        QList<Probe> jobs;
        for (int i = 0; i < results.size(); ++i) {
            if ((i >= ml::probe::serviceCount) != diagnostic || (chosen >= 0 && i != chosen))
                continue;
            const auto& target = ml::probe::targets.at(i);
            jobs.append(Probe{i, target.host, target.path, port, i});
            results[i]->setText("等待检测…");
        }
        controls(true);
        checkSummary->setText(state.mode == "direct" ? "当前为直连模式，经内核检测中…" : "按当前分流策略检测中…");
        checks.start(jobs, 3, 8500);
    }
    void checkSection(QBoxLayout* outer) {
        auto box = section(outer);
        auto head = row();
        head->addWidget(label("连接检查", "h3"), 1);
        diagnose = button("一键诊断", [this] { beginChecks(true); }, "primary", "Activity", "oneClickCheck");
        head->addWidget(diagnose);
        box->addLayout(head);
        report = label("检查订阅、内核、保护和端口状态。连接后经内核请求 Google 和 Cloudflare 的测试地址。", "muted", true);
        report->setObjectName("checkReport");
        box->addWidget(report);
        auto references = row(nullptr, 12);
        box->addLayout(references);
        box->addWidget(rule());
        auto services = row();
        services->addWidget(label("AI 与流媒体", "h3"), 1);
        inspect = button("检测全部服务", [this] { beginChecks(false); }, "subtle", "Globe2", "probeServices");
        services->addWidget(inspect);
        box->addLayout(services);
        box->addWidget(label("仅按当前路由请求公开入口，站点可见出口 IP。不跟随跳转，不保存响应正文。结果不代表登录、播放或会员权限。", "muted", true));
        auto grid = new QGridLayout;
        grid->setHorizontalSpacing(12);
        grid->setVerticalSpacing(5);
        box->addLayout(grid);
        for (int i = 0; i < int(ml::probe::targets.size()); ++i) {
            const auto& target = ml::probe::targets.at(i);
            auto* value = label("—", "muted", true);
            value->setObjectName("serviceResult" + QString::number(i));
            value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            results << value;
            if (i >= ml::probe::serviceCount) {
                references->addWidget(label(target.name, "strong"));
                references->addWidget(value, 1);
                continue;
            }
            const int col = (i % 2) * 2;
            auto* service = button(target.name, [this, i] { beginChecks(false, i); },
                                   "text", "", "serviceProbe" + QString::number(i));
            service->setToolTip("单独检测 " + QString(target.host));
            grid->addWidget(service, i / 2, col);
            grid->addWidget(value, i / 2, col + 1);
            grid->setColumnStretch(col + 1, 1);
        }
        checkSummary = label("可点击单个服务名称重新检测。", "strong", true);
        checkSummary->setObjectName("checkResult");
        box->addWidget(checkSummary);
        connect(&routeWatch, &QTimer::timeout, this, [this] {
            if (!checkedRoute.sameRoute(snapshot()))
                invalidateChecks();
        });
        checks.started = [this](const Probe& p) { results[p.index]->setText("检测中…"); };
        checks.finished = [this](const Probe& p, const Result& r) {
            const auto s = snapshot();
            if (!s.sameRoute(checkedRoute) || (!offline && (!s.connected || !s.alive || (s.strict && !s.protectedNow)))) {
                invalidateChecks();
                return;
            }
            ++attempted;
            if (localCheck ? r.status == 204 : r.verdict == "入口可访问")
                ++passed;
            results[p.index]->setText(r.error.isEmpty()
                ? QString("%1 · %2 · %3 ms").arg(r.verdict).arg(r.status).arg(r.elapsed) : r.error);
            if (!checks.busy()) {
                controls(false);
                checkSummary->setText(localCheck ? ml::probe::advice(passed, attempted)
                    : QString("检测完成   ·   确认入口可访问 %1 / %2   ·   %3")
                          .arg(passed).arg(attempted).arg(QTime::currentTime().toString("HH:mm:ss")));
            }
        };
    }

    void resetIp() {
        for (int i : {0, 1}) {
            ipText[i]->setText("—");
            copyIp[i]->setEnabled(false);
            ipDetail[i]->setText(i && !running ? "启动内核后可查询" : "等待查询");
        }
    }
    void lockIp(bool locked) {
        provider->setEnabled(!locked);
        ipPath->setEnabled(!locked && running);
        refresh->setText(caption(locked ? "取消" : "查询 IP"));
    }
    void stopIp() {
        repeat.stop();
        interval->setCurrentIndex(0);
        for (int idx : ipJobs.cancel())
            ipDetail[idx]->setText("已取消");
        lockIp(false);
    }
    void query() {
        if (ipJobs.busy())
            return;
        const auto source = provider->currentText();
        const auto target = source == "ipapi.co" ? "/json/" : source == "api.ip.sb" ? "/geoip" : "/";
        QList<Probe> jobs;
        resetIp();
        for (int i : {0, 1}) {
            if (i && !running)
                continue;
            if ((i == 0 && ipPath->currentIndex() == 2) || (i == 1 && ipPath->currentIndex() == 1)) {
                ipDetail[i]->setText("未选择此路径");
                continue;
            }
            jobs.push_back({i, source, target, i ? port : 0});
            ipDetail[i]->setText("正在查询…");
        }
        lockIp(true);
        ipJobs.start(jobs, 2, 7000);
    }
    void ipSection(QBoxLayout* outer) {
        auto panel = section(outer);
        auto tools = row(nullptr, 6);
        panel->addLayout(tools);
        tools->addWidget(label("公网 IP", "h3"));
        tools->addStretch();
        provider = options(tools, "ipProvider", "查询来源", {"ipwho.is", "ipapi.co", "api.ip.sb"}, 116);
        ipPath = options(tools, "ipPath", "查询路径", {"对比两路", "仅直连", "仅内核"}, 113);
        ipPath->setCurrentIndex(running ? 0 : 1);
        ipPath->setEnabled(running);
        interval = options(tools, "ipInterval", "仅当前页面可见时自动查询",
                           {"手动刷新", "每 1 分钟", "每 5 分钟", "每 15 分钟"}, 124);
        refresh = button("查询 IP", [this] { ipJobs.busy() ? stopIp() : query(); }, "primary", {}, "ipRefresh");
        tools->addWidget(refresh);
        for (int i : {0, 1}) {
            auto line = row(nullptr, 6);
            panel->addLayout(line);
            auto tag = label(i ? "经内核" : "直连", "chip");
            tag->setFixedWidth(72);
            tag->setAlignment(Qt::AlignCenter);
            line->addWidget(tag);
            auto detail = column(nullptr, 1);
            line->addLayout(detail, 1);
            ipText[i] = label("", "strong", true);
            ipText[i]->setObjectName(i ? "ipCore" : "ipDirect");
            ipDetail[i] = label("", "muted", true);
            ipDetail[i]->setObjectName(i ? "ipCoreDetail" : "ipDirectDetail");
            for (auto text : {ipText[i], ipDetail[i]}) {
                text->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
                text->setTextInteractionFlags(Qt::TextSelectableByMouse);
                detail->addWidget(text);
            }
            copyIp[i] = button(
                "", [this, i] { QApplication::clipboard()->setText(ipText[i]->text()); }, "text", "Copy",
                i ? "copyCoreIp" : "copyDirectIp");
            copyIp[i]->setToolTip(i ? "复制内核出口 IP" : "复制直连 IP");
            copyIp[i]->setAccessibleName(copyIp[i]->toolTip());
            line->addWidget(copyIp[i]);
        }
        resetIp();
        panel->addWidget(
            label("查询或开启定时刷新时，所选第三方会看到各路径的出口 IP。位置仅供参考，失败可切换来源。", "muted",
                  true));
        ipJobs.finished = [this](const Probe& job, const Result& r) {
            const auto& loc = r.location;
            const int i = job.index;
            QStringList info;
            if (r.error.isEmpty()) {
                ipText[i]->setText(loc.ip);
                copyIp[i]->setEnabled(true);
                if (!loc.area.isEmpty())
                    info << loc.area;
                if (!loc.isp.isEmpty())
                    info << loc.isp;
            } else {
                info << r.error << "可切换来源";
            }
            info << QTime::currentTime().toString("HH:mm:ss");
            ipDetail[i]->setText(info.join("  ·  "));
            if (!ipJobs.busy())
                lockIp(false);
        };
        connect(&repeat, &QTimer::timeout, this, [this] {
            if (isVisible() && isEnabled())
                query();
        });
        connect(interval, &QComboBox::currentIndexChanged, this, [this](int i) {
            repeat.stop();
            if (i > 0 && isVisible()) {
                static constexpr int minutes[]{0, 1, 5, 15};
                repeat.start(minutes[i] * 60000);
                query();
            }
        });
        for (auto box : {provider, ipPath})
            connect(box, &QComboBox::currentIndexChanged, this, [this] {
                interval->setCurrentIndex(0);
                resetIp();
            });
    }

    void loadCustom() {
        if (offline)
            return;
        try {
            auto allSites = local::read(local::dataDir() + "/network-sites.dpapi");
            if (!allSites.is_array())
                return;
            for (const auto& entry : allSites) {
                if (sites.size() >= presets().size() + 30)
                    break;
                if (!entry.is_string())
                    continue;
                const auto host = netdetail::websiteHost(QString::fromStdString(entry.get<std::string>()));
                if (!host.isEmpty() && !present(host))
                    sites.append({"自定义", host, 3});
            }
        } catch (...) {
            summary->setText("无法读取本机自定义网站");
        }
    }
    bool present(const QString& host) const {
        return std::any_of(sites.cbegin(), sites.cend(), [&](const Site& s) { return s.host == host; });
    }
    bool saveCustom(const QList<Site>& next) {
        if (offline)
            return true;
        try {
            auto list = local::Json::array();
            for (const auto& s : next)
                if (s.category == 3)
                    list.push_back(s.host.toStdString());
            local::write(local::dataDir() + "/network-sites.dpapi", list);
            return true;
        } catch (...) {
            summary->setText("未能保存网站，列表保持不变");
            return false;
        }
    }
    void addSite() {
        const auto host = netdetail::websiteHost(custom->text());
        if (host.isEmpty()) {
            summary->setText("请输入网站域名，不含账号、端口、路径或参数");
            return;
        }
        if (present(host)) {
            summary->setText("该网站已在列表中");
            return;
        }
        if (sites.size() >= presets().size() + 30) {
            summary->setText("最多添加 30 个自定义网站");
            return;
        }
        auto next = sites;
        next.append({"自定义", host, 3});
        if (!saveCustom(next))
            return;
        sites = next;
        addRow(int(sites.size() - 1));
        custom->clear();
        if (category->currentIndex() != 0)
            category->setCurrentIndex(3);
        showCategory();
        table->selectRow(table->rowCount() - 1);
        table->scrollToBottom();
        summary->setText("已添加 " + host);
    }
    void deleteSite() {
        const int index = table->currentRow();
        if (index < 0 || sites[index].category != 3)
            return;
        auto next = sites;
        next.removeAt(index);
        if (!saveCustom(next))
            return;
        table->removeRow(index);
        sites = next;
        showCategory();
        summary->setText("已移除自定义网站");
    }

    void addRow(int index) {
        table->insertRow(index);
        const auto& s = sites.at(index);
        const QStringList cells{s.title, s.host, "—", "未测试", "—"};
        for (int col = 0; col < Count; ++col) {
            auto item = new QTableWidgetItem(cells[col]);
            if (col <= Host)
                item->setToolTip(cells[col].toHtmlEscaped());
            else
                item->setTextAlignment(Qt::AlignCenter);
            table->setItem(index, col, item);
        }
    }
    void actions() {
        const bool busy = tests.busy();
        const int current = table->currentRow();
        const bool valid = current >= 0 && current < sites.size() && !table->isRowHidden(current);
        one->setEnabled(!busy && valid);
        remove->setEnabled(!busy && valid && sites[current].category == 3);
        all->setText(caption(busy ? "取消" : "批量测试"));
        all->setEnabled(busy || valid);
        for (auto box : {category, parallel, timeout})
            box->setEnabled(!busy);
        path->setEnabled(!busy && running);
        add->setEnabled(!busy);
        custom->setEnabled(!busy);
    }
    void showCategory() {
        int first = -1, count = 0;
        const auto which = category->currentIndex();
        for (int i = 0; i < table->rowCount(); ++i) {
            const bool hide = which && sites[i].category != which;
            table->setRowHidden(i, hide);
            if (!hide) {
                if (first == -1)
                    first = i;
                ++count;
            }
        }
        if (first < 0)
            table->setCurrentCell(-1, -1);
        else if (table->currentRow() < 0 || table->isRowHidden(table->currentRow()))
            table->selectRow(first);
        table->scrollToTop();
        summary->setText(count ? QString("当前列表 %1 个网站，双击可单独测试").arg(count)
                               : "尚无自定义网站，请先添加域名");
        actions();
    }

    void cancelTests() {
        for (int i : tests.cancel())
            table->item(i, State)->setText("已取消");
        actions();
        summary->setText(QString("已取消，完成 %1 / %2").arg(completed).arg(total));
    }
    void startTests(bool batch) {
        if (tests.busy())
            return;
        const bool proxy = running && path->currentIndex() == 1;
        QList<Probe> jobs;
        for (int i = 0; i < table->rowCount(); ++i) {
            if (table->isRowHidden(i) || (!batch && i != table->currentRow()))
                continue;
            jobs.push_back({i, sites[i].host, {}, proxy ? port : 0});
            table->item(i, Route)->setText(proxy ? "经内核" : "直连");
            table->item(i, State)->setText("排队中");
            table->item(i, Duration)->setText("—");
        }
        if (jobs.isEmpty())
            return;
        total = int(jobs.size());
        completed = replies = 0;
        summary->setText(QString("测试中  0 / %1").arg(total));
        tests.start(jobs, 1 + 2 * parallel->currentIndex(), timeout->currentIndex() ? 10000 : 5000);
        actions();
    }
    void siteSection(QBoxLayout* outer) {
        auto panel = section(outer);
        auto tools = row(nullptr, 6);
        panel->addLayout(tools);
        tools->addWidget(label("网站测试", "h3"));
        tools->addStretch();
        category = options(tools, "siteCategory", "批量测试当前列表",
                           {"全部网站", "国内网站", "海外网站", "自定义"}, 111);
        path = options(tools, "sitePath", "测试路径", {"直连", "经内核"}, 95);
        path->setCurrentIndex(running ? 1 : 0);
        parallel = options(tools, "siteParallel", "同时测试的网站数", {"逐个", "3 路并发", "5 路并发"}, 110);
        parallel->setCurrentIndex(1);
        timeout = options(tools, "siteTimeout", "每个网站的超时时间", {"5 秒", "10 秒"}, 86);
        auto edit = row(nullptr, 6);
        panel->addLayout(edit);
        custom = input("输入网站域名，如 example.com");
        custom->setObjectName("siteHost");
        custom->setMaxLength(265);
        edit->addWidget(custom, 1);
        add = button("添加", [this] { addSite(); }, "subtle", {}, "siteAdd");
        remove = button("删除", [this] { deleteSite(); }, "text", {}, "siteRemove");
        remove->setToolTip("仅可删除自定义网站");
        one = button("测试选中", [this] { startTests(false); }, "subtle", {}, "siteSingle");
        all = button(
            "批量测试", [this] { tests.busy() ? cancelTests() : startTests(true); }, "primary", {}, "siteBatch");
        for (auto b : {add, remove, one, all})
            edit->addWidget(b);
        table = new QTableWidget(0, Count);
        table->setObjectName("siteTable");
        table->setHorizontalHeaderLabels({"网站", "域名", "路径", "结果", "耗时"});
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setAlternatingRowColors(true);
        table->setShowGrid(false);
        table->setFrameShape(QFrame::NoFrame);
        table->setWordWrap(false);
        table->setMinimumHeight(180);
        table->setMaximumHeight(320);
        table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(32);
        auto h = table->horizontalHeader();
        h->setMinimumSectionSize(48);
        h->setDefaultAlignment(Qt::AlignCenter);
        h->resizeSection(Name, 90);
        h->setSectionResizeMode(Host, QHeaderView::Stretch);
        h->resizeSection(Route, 66);
        h->resizeSection(State, 109);
        h->resizeSection(Duration, 81);
        table->setStyleSheet("QTableWidget { font-size:13px; background:palette(base); "
                             "alternate-background-color:palette(alternate-base); "
                             "selection-background-color:palette(highlight); "
                             "selection-color:palette(highlighted-text); }"
                             "QTableWidget::item { padding:0 3px; }"
                             "QHeaderView::section { background:palette(alternate-base); border:none; "
                             "font-size:12px; padding:6px 2px; }");
        panel->addWidget(table, 1);
        summary = label("", "strong", true);
        summary->setObjectName("siteStatus");
        summary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        panel->addWidget(summary);
        panel->addWidget(label(
            "仅请求网站首页的 HTTPS 响应头，不跟随跳转。收到 4xx 或 5xx 表示服务器已回应，页面可能仍不可用。",
            "muted", true));
        loadCustom();
        const auto warning = summary->text();
        for (int i = 0; i < sites.size(); ++i)
            addRow(i);
        connect(category, &QComboBox::currentIndexChanged, this, [this] { showCategory(); });
        connect(custom, &QLineEdit::returnPressed, add, &QPushButton::click);
        connect(table, &QTableWidget::currentCellChanged, this, [this] { actions(); });
        connect(table, &QTableWidget::cellDoubleClicked, this, [this] { startTests(false); });
        tests.started = [this](const Probe& job) { table->item(job.index, State)->setText("测试中…"); };
        tests.finished = [this](const Probe& job, const Result& r) {
            const int i = job.index;
            if (r.error.isEmpty()) {
                ++replies;
                table->item(i, State)->setText(QString("HTTP %1").arg(r.status));
                table->item(i, Duration)->setText(QString("%1 ms").arg(r.elapsed));
            } else
                table->item(i, State)->setText(r.error);
            ++completed;
            summary->setText(QString("%1  %2 / %3    收到响应 %4    失败 %5")
                                 .arg(tests.busy() ? "测试中" : "已完成")
                                 .arg(completed)
                                 .arg(total)
                                 .arg(replies)
                                 .arg(completed - replies));
            if (!tests.busy())
                actions();
        };
        showCategory();
        if (!warning.isEmpty())
            summary->setText(warning);
    }
    void hideEvent(QHideEvent* event) override {
        if (checks.busy())
            stopChecks();
        stopIp();
        if (tests.busy())
            cancelTests();
        QWidget::hideEvent(event);
    }

  public:
    Tools(int listener, bool active, bool mock, std::function<CheckState()> state)
        : port(listener), running(active && listener >= 1024 && listener <= 65535), offline(mock), ipJobs(mock),
          tests(mock), checks(mock), snapshot(std::move(state)) {
        setObjectName("networkTools");
        auto main = column(this, 10);
        main->addWidget(
            label(offline   ? "离线演示，所有结果均为模拟数据。"
                  : running ? "直连跳过系统代理，仍可能经过 TUN。经内核使用当前路由规则，出口可能与直连相同。"
                            : "内核未启动，目前只可直连。请先连接或启动内核，再对比出口。",
                  "tip", true));
        checkSection(main);
        main->addWidget(label("网站测试与 IP", "strong"));
        ipSection(main);
        siteSection(main);
    }
};
} // namespace

QWidget* networkTools(int port, bool running, bool offline, std::function<CheckState()> snapshot) {
    return new Tools(port, running, offline, std::move(snapshot));
}
} // namespace ui
