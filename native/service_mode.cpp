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
enum class State { Missing, Off, Ready, Pending, Outdated, Unavailable };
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
        require(svc && owned(svc.get(), &command));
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
    explicit Remote(const string& runtime, bool guarded) {
        const auto state = inspect();
        require(state.state != State::Outdated, "已安装的服务对应其他版本，请卸载后重新安装服务或切回用户模式");
        require(state.state == State::Ready, "MaoLink 服务未运行，请先安装并启动服务，或切回用户模式");
        serverPid = state.pid;
        pipe = connect(pipeName, serverPid, 4000);
        try {
            if (guarded) {
                auto config = Json::parse(runtime);
                config["maolink-guard"] = true;
                wire::send(pipe.get(), config.dump(), 12000);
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
    void stop() noexcept override {
        if (closed.exchange(true))
            return;
        try {
            wire::send(pipe.get(), "stop", 800);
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
std::unique_ptr<Lease> launch(const std::string& runtime, bool guarded) {
    require(!managing, "正在管理 MaoLink 服务，请稍后再连接");
    return std::make_unique<Remote>(runtime, guarded);
}

bool guardActive() {
    const auto state = inspect();
    if (state.state != State::Ready)
        return false;
    auto pipe = connect(pipeName, state.pid, 4000);
    wire::send(pipe.get(), Json{{"guard-control", "status"}}.dump(), 2000);
    auto answer = Json::parse(receive(pipe.get(), 5000, 128));
    wire::send(pipe.get(), "ok", 500);
    return answer.at("active").get<bool>();
}
static void setGuard(bool on) {
    const auto state = inspect();
    require(state.state == State::Ready, "请先安装并启动匹配版本的 MaoLink 服务以管理网络保护");
    auto pipe = connect(pipeName, state.pid, 4000);
    wire::send(pipe.get(), Json{{"guard-control", on ? "arm" : "release"}}.dump(), 2000);
    auto answer = Json::parse(receive(pipe.get(), 5000, 128));
    wire::send(pipe.get(), "ok", 500);
    require(answer.at("active") == on, on ? "无法确认 Windows 网络保护已启用" : "Windows 网络保护尚未解除");
}
void armGuard() { setGuard(true); }
void releaseGuard() { setGuard(false); }

class Panel final : public QWidget {
    std::function<bool()> occupied;
    bool offline;
    QLabel* statusLabel = ui::label("", "muted", true);
    QLabel* notice = ui::label("", "warning", true);
    QPushButton *user, *serviceButton, *install, *start, *stop, *remove;
    void refresh(QString info = {}) {
        const auto current = offline ? Status{} : inspect();
        const auto state = current.state;
        const auto msg = offline                    ? "离线检查，未访问系统服务"
                         : state == State::Missing  ? "服务未安装"
                         : state == State::Off      ? "服务已停止"
                         : state == State::Ready    ? "服务运行中"
                         : state == State::Pending  ? "服务状态正在变化"
                         : state == State::Outdated ? "服务版本不匹配"
                                                    : "无法核对系统服务，请检查权限或同名服务";
        const bool on = enabled() && !offline;
        statusLabel->setText(QString(on ? "服务模式" : "用户模式") + "  ·  " + msg);
        user->setChecked(!on);
        serviceButton->setChecked(on);
        install->setVisible(state == State::Missing);
        start->setVisible(state == State::Off);
        stop->setVisible(state == State::Ready);
        remove->setVisible(state == State::Ready || state == State::Off || state == State::Outdated);
        serviceButton->setEnabled(!offline &&
                                  (state == State::Missing || state == State::Ready || state == State::Off));
        if (info.isEmpty() && managing)
            info = "正在等待 Windows 完成服务操作…";
        if (info.isEmpty() && state == State::Outdated)
            info = "请卸载旧服务，再为当前版本重新安装";
        if (info.isEmpty() && on && state != State::Ready)
            info = "服务不可用，请启动服务或切回用户模式";
        if (info.isEmpty() && occupied())
            info = "请先断开连接并停止内核，再切换模式或管理服务";
        notice->setText(info);
        notice->setVisible(!info.isEmpty());
    }
    bool idle() {
        if (managing || offline || occupied()) {
            refresh();
            return false;
        }
        return true;
    }
    void choose(bool on) {
        if (!idle())
            return;
        if (on) {
            auto state = inspect().state;
            if (state == State::Missing || state == State::Off) {
                operation(state == State::Missing ? Action::Install : Action::Start, true);
                return;
            }
            if (state != State::Ready) {
                refresh("服务暂不可用，请刷新状态或使用用户模式");
                return;
            }
        }
        refresh(persist(on) ? QString{} : QString("未能保存运行模式，请检查本机设置目录权限"));
    }
    void operation(Action action, bool switchAfter = false) {
        if (!idle())
            return;
        const auto question = action == Action::Install ? "安装 MaoLinkCore 到 Program Files 并启动服务？服务随 "
                                                          "Windows 启动，仅为安装用户的当前版本运行内置 Mihomo。"
                              : action == Action::Start ? "启动 MaoLinkCore 服务？"
                              : action == Action::Stop
                                  ? "停止 MaoLinkCore，切回用户模式？服务会在下次开机时启动待命。"
                                  : "卸载 MaoLinkCore 并删除服务组件，切回用户模式？本机配置将保留。";
        if (!ui::confirm(this, "管理内核服务", QString(question) + "\n仅此操作请求管理员权限。") || !idle()) {
            refresh();
            return;
        }
        managing = true;
        setEnabled(false);
        notice->setText("正在等待 Windows 完成服务操作…");
        notice->show();
        // Keep the requested operation alive even if the user navigates away from this page.
        auto watcher = new QFutureWatcher<QString>(qApp);
        QObject::connect(watcher, &QFutureWatcher<QString>::finished, qApp,
                         [panel = QPointer<Panel>(this), action, switchAfter, watcher] {
                             auto result = watcher->result();
                             watcher->deleteLater();
                             managing = false;
                             if ((result.isEmpty() || result == leftovers) && (!panel || !panel->occupied())) {
                                 if (action == Action::Remove || action == Action::Stop) {
                                     if (!persist(false))
                                         result = "请手动切回用户模式";
                                 } else if (switchAfter && (inspect().state != State::Ready || !persist(true)))
                                     result = "服务已操作，请检查状态后再选择服务模式";
                             }
                             if (panel) {
                                 panel->setEnabled(true);
                                 panel->refresh(result);
                             }
                         });
        const auto window = reinterpret_cast<HWND>(this->window()->winId());
        const auto helper = fs::path(ml::package::root().toStdWString()) / hostFile;
        watcher->setFuture(QtConcurrent::run([action, window, helper] { return manage(action, window, helper); }));
    }

  public:
    Panel(std::function<bool()> busy, bool dryRun) : occupied(std::move(busy)), offline(dryRun) {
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
        body->addWidget(ui::label("用户模式以当前权限运行。服务模式仅支持内置 Mihomo，可由后台服务启用 TUN。"
                                  "客户端退出时内核停止，服务继续待命。",
                                  "muted", true));
        auto line = ui::row();
        body->addLayout(line);
        install = ui::button("安装并启动", [this] { operation(Action::Install); }, "subtle", {}, "installService");
        start = ui::button("启动服务", [this] { operation(Action::Start); }, "subtle", {}, "startService");
        stop = ui::button("停止服务", [this] { operation(Action::Stop); }, "subtle", {}, "stopService");
        remove = ui::button("卸载服务", [this] { operation(Action::Remove); }, "text", {}, "removeService");
        for (auto button : {install, start, stop, remove})
            line->addWidget(button);
        line->addStretch();
        line->addWidget(ui::button("刷新状态", [this] { refresh(); }, "text", "RefreshCw", "refreshService"));
        body->addWidget(notice);
        refresh();
        if (offline)
            setEnabled(false);
    }
};
} // namespace ml::serviceMode

QWidget* ui::serviceModeControls(std::function<bool()> occupied, bool offline) {
    return new ml::serviceMode::Panel(std::move(occupied), offline);
}
