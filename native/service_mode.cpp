#include "service_mode.hpp"
#include "package.hpp"
#include "service_mode_protocol.hpp"
#include "service_mode_policy.hpp"
#include "service_mode_digest.hpp"
#include "platform.hpp"
#include "preferences.hpp"
#include "widgets.hpp"
#include <shellapi.h>
#include <QtConcurrent/QtConcurrentRun>
#include <atomic>

namespace ml::serviceMode {
namespace {
using namespace wire;
using Json = nlohmann::json;
std::atomic_bool selected{false};
std::atomic_bool managing{false};
std::atomic_bool requestedGuard{false};
struct Status {
    State state = State::Unavailable;
    DWORD pid = 0;
};
Status inspect() noexcept {
    try {
        auto manager = service(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT));
        require(bool(manager));
        auto svc = service(OpenServiceW(manager.get(), serviceName, SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS));
        if (!svc && GetLastError() == ERROR_SERVICE_DOES_NOT_EXIST)
            return {State::Missing};
        wstring command;
        const auto image = svc ? installedImage(svc.get(), &command) : ServiceImage::Unknown;
        require(image != ServiceImage::Unknown);
        if (image == ServiceImage::Legacy)
            return {State::Outdated};
        static const auto digest = Verified(QCoreApplication::applicationFilePath().toStdWString()).digest;
        if (!command.ends_with(L" " + wstring(digest.begin(), digest.end())))
            return {State::Outdated};
        auto info = status(svc.get());
        if (info.dwCurrentState == SERVICE_STOPPED)
            return {State::Off};
        if (info.dwCurrentState == SERVICE_RUNNING && info.dwProcessId)
            return {State::Ready, info.dwProcessId};
        return {State::Pending};
    } catch (...) {
        return {};
    }
}

bool persist(bool on) {
    try {
        QSettings s(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        s.setValue("serviceMode", on);
        s.sync();
        if (s.status() != QSettings::NoError)
            return false;
        selected = on;
        return true;
    } catch (...) {
        return false;
    }
}
Handle connect(const wstring& name, DWORD serverPid, DWORD ms) {
    const auto end = GetTickCount64() + ms;
    do {
        Handle pipe(CreateFileW(name.c_str(), pipeRights, 0, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr));
        if (pipe.get() != INVALID_HANDLE_VALUE) {
            ULONG peer = 0;
            require(GetNamedPipeServerProcessId(pipe.get(), &peer) && peer == serverPid,
                    "无法核对 MaoLink 服务身份，已取消连接");
            return pipe;
        }
        const auto error = GetLastError();
        require(error == ERROR_PIPE_BUSY || error == ERROR_FILE_NOT_FOUND,
                "无法连接 MaoLink 服务，请使用安装服务的账号或重新安装服务");
        WaitNamedPipeW(name.c_str(), 120);
        Sleep(15);
    } while (GetTickCount64() < end);
    throw std::runtime_error("MaoLink 服务忙，请关闭其他会话或重新启动服务");
}
class Remote final : public Lease {
    Handle pipe;
    wstring api;
    DWORD serverPid{}, childPid{};
    std::atomic_bool closed{false};

  public:
    explicit Remote(const string& runtime, bool guarded, bool concord = false) {
        const auto state = inspect();
        require(state.state != State::Outdated, "已安装的服务对应其他版本，请卸载后重新安装服务或切回用户模式");
        require(state.state == State::Ready, "MaoLink 服务未运行，请先安装并启动服务，或切回用户模式");
        serverPid = state.pid;
        pipe = connect(pipeName, serverPid, 4000);
        try {
            if (guarded || concord) {
                auto config = Json::parse(runtime);
                if (concord)
                    config["maolink-concord"] = true;
                if (guarded)
                    config["maolink-guard"] = true;
                const auto payload = config.dump();
                // A failed write or missing reply can still leave persistent filters in place.
                if (guarded)
                    requestedGuard = true;
                wire::send(pipe.get(), payload, 12000);
            } else
                wire::send(pipe.get(), runtime, 12000);
            const auto answer = Json::parse(receive(pipe.get(), 16000, 512));
            childPid = answer.at("pid").get<DWORD>();
            const auto token = answer.at("channel").get<string>();
            require(childPid && digestText(token));
            api = pipeName + wstring(L".") + wstring(token.begin(), token.end());
        } catch (...) {
            throw std::runtime_error("服务未能启动内置内核，请检查配置。更新客户端后请卸载并重新安装服务");
        }
    }
    ~Remote() override { stop(); }
    bool alive() const noexcept override {
        DWORD available = 0;
        return !closed && PeekNamedPipe(pipe.get(), nullptr, 0, nullptr, &available, nullptr);
    }
    DWORD pid() const noexcept override { return childPid; }
    void stop(bool cancelProxyStart = false) noexcept override {
        if (closed.exchange(true))
            return;
        try {
            wire::send(pipe.get(), cancelProxyStart ? "undo" : "stop", 800);
            if (receive(pipe.get(), 4000, 16) == "stopped")
                wire::send(pipe.get(), "ok", 500);
        } catch (...) {
            // Closing the lease also tears down the service-owned job.
        }
    }
    Json request(const wstring& path, const wchar_t* method, const Json& body, int timeout) const override {
        require(alive(), "MaoLink 服务或内核已停止，请检查服务状态");
        auto channel = connect(api, serverPid, 2000);
        const Json cmd{{"path", ascii(path)}, {"method", ascii(method)}, {"body", body}};
        wire::send(channel.get(), cmd.dump());
        auto response = receive(channel.get(), DWORD(timeout) + 1800);
        wire::send(channel.get(), "ok", 500);
        auto result = Json::parse(response, nullptr, false);
        require(result.is_object(), "MaoLink 服务返回了无效数据");
        return result;
    }
};

enum class Action { Install, Start, Stop, Remove };
const QString leftovers = "服务已卸载，Program Files 下的旧服务目录仍有文件，已保留";
QString manage(Action action, HWND window, const fs::path& helper) {
    try {
        const Verified held(helper, MAOLINK_HOST_DIGEST);
        const wstring command = action == Action::Install ? L"--install " + std::to_wstring(GetCurrentProcessId())
                                : action == Action::Start ? L"--start"
                                : action == Action::Stop  ? L"--stop"
                                                          : L"--uninstall";
        const auto working = helper.parent_path();
        const auto initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        struct Cleanup {
            HRESULT result;
            ~Cleanup() {
                if (SUCCEEDED(result))
                    CoUninitialize();
            }
        } cleanup{initialized};
        SHELLEXECUTEINFOW exec{};
        exec.cbSize = sizeof exec;
        exec.hwnd = window;
        exec.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        exec.lpFile = helper.c_str();
        exec.lpParameters = command.c_str();
        exec.lpDirectory = working.c_str();
        exec.lpVerb = L"runas";
        exec.nShow = SW_HIDE;
        if (!ShellExecuteExW(&exec))
            return GetLastError() == ERROR_CANCELLED ? "已取消管理员授权" : "无法请求管理员权限，请检查服务组件";
        Handle process(exec.hProcess);
        if (!process || WaitForSingleObject(process.get(), 45000) != WAIT_OBJECT_0)
            return "操作尚未完成，请稍后刷新服务状态";
        DWORD code = 1;
        if (GetExitCodeProcess(process.get(), &code) && code == ERROR_DIR_NOT_EMPTY && action == Action::Remove)
            return leftovers;
        if (code != 0)
            return "服务操作失败，请检查管理员权限、安装目录和内置内核文件";
        return {};
    } catch (const std::exception&) {
        return "服务组件缺失或校验未通过，请完整解压同版本程序";
    }
}
} // namespace

bool enabled() noexcept {
    return selected.load();
}
bool operationPending() noexcept {
    return managing.load();
}
State state() noexcept {
    return inspect().state;
}
QString selectForConnection(bool service, State expected, std::uintptr_t window) {
    if (managing.exchange(true))
        return "服务操作尚未完成，请稍后重试";
    struct Reset {
        ~Reset() { managing = false; }
    } reset;
    if (service) {
        auto current = state();
        if (current != State::Ready) {
            // Never turn consent to start a service into permission to install one.
            if (current != expected || (current != State::Off && current != State::Missing))
                return "服务状态已变化，请重新点击连接";
            const auto helper = fs::path(ml::package::root().toStdWString()) / hostFile;
            const auto error = manage(current == State::Off ? Action::Start : Action::Install,
                                      reinterpret_cast<HWND>(window), helper);
            if (!error.isEmpty())
                return error;
            if (state() != State::Ready)
                return "未能确认服务运行状态，请稍后重新连接";
        }
    }
    if (service != enabled() && !persist(service))
        return "未能保存运行模式，请检查本机设置目录权限";
    return {};
}
void checkPolicy(const nlohmann::json& config) {
    try {
        wire::Policy{}.validate(config);
    } catch (...) {
        throw std::runtime_error("此配置不兼容服务模式，请检查 DNS 和分流规则，或切换为用户模式");
    }
}
bool helperVerified() noexcept {
    try {
        const auto helper = fs::path(ml::package::root().toStdWString()) / hostFile;
        const Verified held(helper, MAOLINK_HOST_DIGEST);
        return digestText(held.digest);
    } catch (...) {
        return false;
    }
}
void load() noexcept {
    try {
        QSettings s(local::dataDir() + "/appearance.ini", QSettings::IniFormat);
        selected = s.value("serviceMode", false).toBool();
    } catch (...) {
        selected = false;
    }
}
std::unique_ptr<Lease> launch(const std::string& runtime, bool guarded, bool concord) {
    require(!managing, "正在管理 MaoLink 服务，请稍后再连接");
    return std::make_unique<Remote>(runtime, guarded, concord);
}

bool guardRequested() noexcept {
    return requestedGuard.load();
}
void resetGuardRequest() noexcept {
    requestedGuard = false;
}
static bool guardControl(const char* command) {
    const auto state = inspect();
    require(state.state == State::Ready, "请先安装并启动匹配版本的 MaoLink 服务以管理网络保护");
    auto pipe = connect(pipeName, state.pid, 4000);
    wire::send(pipe.get(), Json{{"guard-control", command}}.dump(), 2000);
    auto answer = Json::parse(receive(pipe.get(), 5000, 128));
    wire::send(pipe.get(), "ok", 500);
    return answer.at("active").get<bool>();
}
std::optional<bool> guardState() noexcept {
    try {
        return guardControl("status");
    } catch (...) {
        // A stopped or busy service does not establish that the filters were removed.
        return std::nullopt;
    }
}
void releaseGuard() {
    require(!guardControl("release"), "Windows 网络保护尚未解除");
}

class Panel final : public QWidget {
    std::function<bool()> occupied;
    bool offline;
    std::function<void(std::function<void()>)> prepare;
    std::function<void(bool, const QString&)> changed;
    std::function<bool()> guarded;
    Status shown;
    QLabel* statusLabel = ui::label("", "muted", true);
    QLabel* notice = ui::label("", "warning", true);
    QPushButton *user, *serviceButton, *install, *start, *stop, *remove, *refreshButton;
    QPushButton* manageButton;
    bool details = false;

    bool idle() const { return !offline && !managing && !occupied(); }
    bool allowed(Action action, State state) const {
        switch (action) {
        case Action::Install:
            return state == State::Missing;
        case Action::Start:
            return state == State::Off;
        case Action::Stop:
            return state == State::Ready && !guarded();
        case Action::Remove:
            return state == State::Outdated || ((state == State::Ready || state == State::Off) && !guarded());
        }
        return false;
    }
    void refresh(QString info = {}) {
        shown = offline ? Status{} : inspect();
        const auto state = shown.state;
        const auto msg = offline                    ? "离线检查，未访问系统服务"
                         : state == State::Missing  ? "服务未安装"
                         : state == State::Off      ? "服务已停止"
                         : state == State::Ready    ? "服务运行中"
                         : state == State::Pending  ? "服务状态正在变化"
                         : state == State::Outdated ? "服务版本不匹配"
                                                    : "无法核对系统服务，请检查权限或同名服务";
        const bool on = enabled() && !offline;
        const bool available = idle();
        statusLabel->setText(on ? QString("服务模式  ·  ") + msg : QStringLiteral("用户模式  ·  免安装"));
        user->setChecked(!on);
        serviceButton->setChecked(on);
        const bool installed = state == State::Ready || state == State::Off || state == State::Outdated;
        const bool show = on || (installed && details) || state == State::Outdated || guarded();
        manageButton->setVisible(!on && installed && state != State::Outdated && !guarded());
        manageButton->setText(details ? "收起服务管理" : "管理已安装的服务");
        install->setVisible(on && state == State::Missing);
        start->setVisible(show && state == State::Off);
        stop->setVisible(show && state == State::Ready);
        remove->setVisible(show && installed);
        refreshButton->setVisible(show || state == State::Pending || state == State::Unavailable);
        user->setEnabled(available && !guarded());
        serviceButton->setEnabled(available &&
                                  (state == State::Missing || state == State::Ready || state == State::Off));
        install->setEnabled(available);
        start->setEnabled(available);
        stop->setEnabled(available && allowed(Action::Stop, state));
        remove->setEnabled(available && allowed(Action::Remove, state));
        if (info.isEmpty() && managing)
            info = "正在等待 Windows 完成服务操作…";
        if (info.isEmpty() && !offline && occupied())
            info = "请先断开连接或等待当前操作完成，再切换模式或管理服务";
        if (info.isEmpty() && !offline && !on && (state == State::Unavailable || state == State::Pending))
            info = msg;
        if (info.isEmpty() && state == State::Outdated)
            info = "请卸载旧服务，再为当前版本重新安装。卸载会解除网络保护。";
        if (info.isEmpty() && !offline && guarded())
            info = state == State::Ready ? "切回用户模式或停止服务前，请先解除网络保护。"
                                         : "请先恢复服务并解除网络保护，再切回用户模式。";
        if (info.isEmpty() && on && state != State::Ready)
            info = "服务不可用，请启动服务或切回用户模式";
        notice->setText(info);
        notice->setVisible(!info.isEmpty());
    }
    void choose(bool on) {
        // Restore the actual selection before a confirmation dialog or an asynchronous warm-up shutdown.
        refresh();
        if (!idle() || (!on && guarded()))
            return;
        if (on && (shown.state == State::Missing || shown.state == State::Off)) {
            operation(shown.state == State::Missing ? Action::Install : Action::Start);
            return;
        }
        if (on == enabled() || (on && shown.state != State::Ready))
            return;
        prepare([panel = QPointer<Panel>(this), on] {
            if (!panel)
                return;
            panel->refresh();
            if (!panel->idle() || (!on && panel->guarded()))
                return;
            if (on && panel->shown.state != State::Ready) {
                panel->refresh("服务状态已变化，请确认服务运行后再选择服务模式");
                return;
            }
            if (!persist(on)) {
                panel->refresh("未能保存运行模式，请检查本机设置目录权限");
                return;
            }
            panel->refresh();
            panel->changed(false, {});
        });
    }
    void operation(Action action) {
        refresh();
        const auto state = shown.state;
        if (!idle() || !allowed(action, state))
            return;
        const auto question =
            action == Action::Install ? "安装 MaoLinkCore 到 Program Files，启动并切换到服务模式？"
                                        "服务随 Windows 启动，仅为安装用户运行随包内核。"
            : action == Action::Start ? "启动 MaoLinkCore 并切换到服务模式？"
            : action == Action::Stop
                ? "停止 MaoLinkCore 并切回用户模式？服务会在下次开机时启动待命。"
                : "卸载 MaoLinkCore 并切回用户模式？卸载会解除网络保护，Windows 可能直接访问网络。"
                  "本机配置将保留。";
        QPointer<Panel> panel(this);
        if (!ui::confirm(this, "管理内核服务", QString(question) + "\n仅此操作请求管理员权限。") || !panel)
            return;
        panel->refresh();
        if (!idle() || shown.state != state || !allowed(action, state))
            return;
        prepare([panel, action, state] {
            if (!panel)
                return;
            panel->refresh();
            if (panel->idle() && panel->shown.state == state && panel->allowed(action, state))
                panel->run(action);
        });
    }
    void run(Action action) {
        managing = true;
        setEnabled(false);
        refresh();
        // A page can be rebuilt during UAC. Complete the operation and notify its surviving window.
        auto watcher = new QFutureWatcher<QString>(qApp);
        QObject::connect(
            watcher, &QFutureWatcher<QString>::finished, qApp,
            [panel = QPointer<Panel>(this), owner = QPointer<QWidget>(window()), action, watcher, previous = shown,
             callback = changed, busy = occupied] {
                auto result = watcher->result();
                watcher->deleteLater();
                managing = false;
                const auto current = inspect();
                const bool enable = action == Action::Install || action == Action::Start;
                const auto expected = enable ? State::Ready : action == Action::Stop ? State::Off : State::Missing;
                const bool completed = (result.isEmpty() || result == leftovers) && current.state == expected;
                if (completed) {
                    if (owner && busy())
                        result = "服务状态已更新，请等待当前操作完成后再选择运行模式";
                    else if (!persist(enable))
                        result = "服务状态已更新，请检查本机设置目录权限并重新选择运行模式";
                } else if (result.isEmpty() || result == leftovers)
                    result = "未能确认操作后的服务状态，请刷新状态并重试";
                if (panel) {
                    panel->setEnabled(true);
                    panel->refresh(result);
                }
                if (owner &&
                    (!panel || completed || current.state != previous.state || current.pid != previous.pid))
                    callback(completed && action == Action::Remove, result);
            });
        const auto windowHandle = reinterpret_cast<HWND>(window()->winId());
        const auto helper = fs::path(ml::package::root().toStdWString()) / hostFile;
        watcher->setFuture(
            QtConcurrent::run([action, windowHandle, helper] { return manage(action, windowHandle, helper); }));
    }

  public:
    Panel(std::function<bool()> busy, bool dryRun, std::function<void(std::function<void()>)> before,
          std::function<void(bool, const QString&)> notify, std::function<bool()> isGuarded)
        : occupied(std::move(busy)), offline(dryRun), prepare(std::move(before)), changed(std::move(notify)),
          guarded(std::move(isGuarded)) {
        setObjectName("serviceModeControls");
        statusLabel->setObjectName("serviceModeStatus");
        auto body = ui::column(this, 9);
        auto top = ui::row();
        body->addLayout(top);
        auto title = ui::column(nullptr, 4);
        auto* modeLabel = ui::label("内核运行模式", "strong");
        ui::bindCaption(modeLabel);
        title->addWidget(modeLabel);
        title->addWidget(statusLabel);
        top->addLayout(title, 1);
        user = ui::button("用户模式", [this] { choose(false); }, "subtle", {}, "modeUser");
        serviceButton = ui::button("服务模式", [this] { choose(true); }, "subtle", {}, "modeService");
        for (auto button : {user, serviceButton}) {
            button->setCheckable(true);
            top->addWidget(button);
        }
        body->addWidget(ui::label("用户模式无需安装服务。选择服务模式后，可通过管理员授权安装服务，使用 TUN 和系统断网保护。",
                                  "muted", true));
        auto line = ui::row();
        body->addLayout(line);
        manageButton = ui::button("管理已安装的服务", [this] {
            details = !details;
            refresh();
        }, "text", {}, "manageService");
        line->addWidget(manageButton);
        install = ui::button("安装并启动", [this] { operation(Action::Install); }, "subtle", {}, "installService");
        start = ui::button("启动服务", [this] { operation(Action::Start); }, "subtle", {}, "startService");
        stop = ui::button("停止服务", [this] { operation(Action::Stop); }, "subtle", {}, "stopService");
        remove = ui::button("卸载服务", [this] { operation(Action::Remove); }, "text", {}, "removeService");
        for (auto button : {install, start, stop, remove})
            line->addWidget(button);
        line->addStretch();
        refreshButton = ui::button(
            "刷新状态",
            [this] {
                const auto previous = shown;
                refresh();
                if (!managing && (guarded() || previous.state != shown.state || previous.pid != shown.pid))
                    changed(false, {});
            },
            "text", "RefreshCw", "refreshService");
        line->addWidget(refreshButton);
        body->addWidget(notice);
        refresh();
        if (offline)
            setEnabled(false);
    }
};
} // namespace ml::serviceMode

ui::ConnectionChoice ui::connectionChoice(QWidget* owner, ml::serviceMode::State state, bool strict, bool locked, bool tun) {
    using State = ml::serviceMode::State;
    const bool usable = state == State::Missing || state == State::Ready || state == State::Off;
    const bool outdated = state == State::Outdated;
    QDialog box(owner, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    box.setWindowTitle("MaoLink");
    box.setObjectName("connectionChoice");
    box.setFixedWidth(512);
    if (owner->testAttribute(Qt::WA_DontShowOnScreen))
        box.setAttribute(Qt::WA_DontShowOnScreen);
    auto* body = column(&box, 12, 18, 18);
    body->addWidget(label(locked ? "恢复服务保护" : "选择连接方式", "h2"));
    if (locked)
        body->addWidget(label("之前的网络保护可能仍在生效。请先恢复服务，再连接。", "warning", true));

    ConnectionChoice answer = ConnectionChoice::Cancel;
    auto option = [&](QString title, QString description, QString glyph, QString action,
                      QString name, ConnectionChoice choice) {
        auto* card = surface();
        body->addWidget(card);
        auto* layout = row(card, 16, 14, 14);
        auto* info = column(nullptr, 5);
        layout->addLayout(info, 1);
        auto* header = row(nullptr, 7);
        auto* mark = label("");
        setGlyph(mark, glyph, 17);
        header->addWidget(mark);
        header->addWidget(label(title, "strong"), 1);
        info->addLayout(header);
        auto* details = label(description, "muted", true);
        details->setObjectName(name + "Details");
        info->addWidget(details);
        if (action.isEmpty())
            return;
        auto* select = button(action, [&, choice] {
            answer = choice;
            box.accept();
        }, "subtle", {}, name);
        select->setAccessibleDescription(description);
        select->setAutoDefault(false);
        select->setMinimumWidth(128);
        layout->addWidget(select);
    };
    if (!locked) {
        QString description = strict ? "开启「允许直连回退」，按原路由规则连接。代理异常时可能暴露公网 IP。"
                                     : "使用当前账号权限运行，保留「允许直连回退」。";
        if (tun)
            description += "TUN 仍需以管理员身份运行应用。";
        option("用户模式 · 免安装", description, "Monitor", "用户模式连接", "connectUser", ConnectionChoice::User);
    }
    QString description = state == State::Missing ? "需管理员授权安装服务，服务随 Windows 启动。"
                        : state == State::Off ? "需管理员授权启动已安装的服务。"
                        : state == State::Ready ? "服务已启动。"
                        : outdated ? "服务版本不匹配。请卸载旧服务，再安装当前版本。"
                        : state == State::Pending ? "服务状态正在变化，请稍后重试。"
                        : "无法核对服务状态，请检查系统权限后重试。";
    if (usable)
        description += strict ? "使用全局代理，内核异常退出时阻止直连。"
                              : "保留「允许直连回退」，不会开启断网保护。";
    const auto title = outdated ? "管理旧服务" : state == State::Missing ? "安装服务并连接"
                     : state == State::Off ? "启动服务并连接" : usable ? "服务模式连接" : "";
    option(usable && strict ? "服务模式 · 断网保护" : "服务模式", description, "Shield", title, "connectService",
           outdated ? ConnectionChoice::Manage : ConnectionChoice::Service);
    auto* footer = row();
    body->addLayout(footer);
    if (!locked)
        footer->addWidget(label("记住本次选择，可在「设置管理 → 网络」中更改。", "muted", true), 1);
    else
        footer->addStretch();
    auto* cancel = button("取消", [&] { box.reject(); }, "text", {}, "cancel");
    cancel->setDefault(true);
    cancel->setFocus();
    footer->addWidget(cancel);
    box.exec();
    return answer;
}

QWidget* ui::serviceModeControls(std::function<bool()> occupied, bool offline,
                                 std::function<void(std::function<void()>)> prepare,
                                 std::function<void(bool removed, const QString& message)> changed, std::function<bool()> guarded) {
    return new ml::serviceMode::Panel(std::move(occupied), offline, std::move(prepare), std::move(changed),
                                      std::move(guarded));
}
