#include "window.hpp"
#include "service_mode.hpp"
#include "package.hpp"
using namespace ui;

namespace {
QString optionsPath() {
    return local::dataDir() + "/network-options.dpapi";
}
QVBoxLayout* section(QVBoxLayout* parent) {
    auto* card = surface();
    parent->addWidget(card);
    return column(card, 10, 14, 12);
}
} // namespace

ml::CoreImage Window::chosenCore() const {
    if (!network && ml::serviceMode::enabled())
        return {};
    if (ml::package::hasSingBox && runtime.sing)
        return {QString::fromLatin1(ml::singBoxVersion), {}, {}};
    return installed;
}
QString Window::coreName() const {
    const auto version = running ? activeCore : chosenCore().version();
    return version.startsWith("sing-box") ? version : "Mihomo " + version;
}
void Window::loadRuntime() {
    try {
        runtime = ml::RuntimeOptions::from(local::read(optionsPath()));
        if (!ml::package::hasSingBox)
            runtime.sing = false; // Leave the full edition's saved choice intact on startup.
    } catch (...) {
        log("无法读取内核与网络设置，已使用默认值", Level::Warning);
    }
}
bool Window::storeRuntime(const ml::RuntimeOptions& next) {
    try {
        const auto saved = next.serialize();
        const auto normalized = ml::RuntimeOptions::from(saved);
        if (!network)
            local::write(optionsPath(), saved);
        runtime = normalized;
        return true;
    } catch (const std::runtime_error& e) {
        notify(QString::fromUtf8(e.what()));
    } catch (...) {
        notify("网络设置保存失败，原设置已保留");
    }
    return false;
}

void Window::advanced(QVBoxLayout* body) {
    auto* run = section(body);
    run->addWidget(label("运行模式", "h3"));
    run->addWidget(ui::serviceModeControls([this] { return running || busy; }, bool(network)));
    run->addWidget(label("服务模式使用内置 Mihomo。切回用户模式后，恢复下方保存的内核选择。", "muted", true));
    auto* protection = section(body);
    auto* protectionRow = row();
    protection->addLayout(protectionRow);
    protectionRow->addWidget(titleBlock("Shield", "允许直连回退", "默认关闭，代理故障时保持系统级断网保护"), 1);
    auto* fallback = optionSwitch("允许直连回退", "allowDirectFallback", runtime.allowDirectFallback, {});
    protectionRow->addWidget(fallback);
    protection->addWidget(label("关闭时，连接需要内置 Mihomo 服务并使用全局代理。网络保护在内核或程序崩溃时仍生效；"
                                "主动断开或退出可解除保护。开启后恢复常规路由和故障处理，可能暴露本地公网 IP。",
                                "tip", true));
    auto* unlock = button("解除网络保护", [this] {
        if (busy || connected() || network ||
            !confirm(this, "解除网络保护", "解除后 Windows 可直接访问网络，可能暴露本地公网 IP。继续吗？"))
            return;
        guardPending = true;
        disconnectCore();
    }, "subtle", "Shield", "releaseNetworkGuard");
    unlock->setEnabled(!connected() && !network);
    protection->addWidget(unlock);
    fallback->setEnabled(!connected());
    auto* panel = section(body);
    auto* head = row();
    panel->addLayout(head);
    head->addWidget(titleBlock("Cpu", "用户模式内核", "该选项仅在用户模式下生效"), 1);
    auto* core = new QComboBox;
    core->setObjectName("coreChoice");
    core->setAccessibleName("用户模式内核");
    core->addItem("Mihomo  " + installed.version());
    if (ml::package::hasSingBox)
        core->addItem(QString::fromLatin1(ml::singBoxVersion));
    else
        core->setEnabled(false);
    core->setCurrentIndex(ml::package::hasSingBox && runtime.sing ? 1 : 0);
    core->setMinimumWidth(188);
    head->addWidget(core);
    auto* note = label("", "tip", true);
    panel->addWidget(note);
    auto refresh = [core, note] {
        if (!ml::package::hasSingBox) {
            note->setText("精简版内置 Mihomo，支持 TUN、地理规则和订阅导入导出。运行 sing-box 请使用完整版。");
            return;
        }
        note->setText(
            core->currentIndex()
                ? "sing-box 支持系统代理、本地端口、手选组与常用分流。TUN、自动组、地理规则和规则集请使用 "
                  "Mihomo。每栏 DNS 仅支持一个地址。"
                : "Mihomo 支持 TUN、订阅自动组、地理规则与内嵌规则集。");
    };
    connect(core, &QComboBox::currentIndexChanged, note, refresh);
    refresh();
    panel->addWidget(rule());
    auto* v6 = row();
    panel->addLayout(v6);
    v6->addWidget(titleBlock("Globe2", "IPv6", "允许内核解析 IPv6 地址，不更改 Windows 网卡设置"), 1);
    auto* enable6 = optionSwitch("IPv6", "runtimeIPv6", runtime.ipv6, {});
    v6->addWidget(enable6);

    auto* dns = section(body);
    auto* bar = row();
    dns->addLayout(bar);
    bar->addWidget(titleBlock("Server", "DNS 覆写", "只影响内核，关闭后使用默认解析和订阅的节点 DNS"), 1);
    auto* fields = new QWidget;
    auto* form = column(fields, 7);
    auto* toggle =
        optionSwitch("DNS 覆写", "runtimeDNS", runtime.dnsOverride, [fields](bool on) { fields->setVisible(on); });
    bar->addWidget(toggle);
    auto add = [&](const QString& title, const QString& name, const QStringList& initial, const QString& hint) {
        form->addWidget(label(title, "strong"));
        auto* edit = input(hint, {}, initial.join(", "));
        edit->setMaxLength(4096);
        edit->setObjectName(name);
        edit->setAccessibleName(title);
        form->addWidget(edit);
        return edit;
    };
    auto* resolvers = add("常规 DNS", "dnsServers", runtime.servers, "https://dns.alidns.com/dns-query");
    auto* node =
        add("节点域名 DNS（可选）", "dnsNodes", runtime.nodeServers, "留空沿用账号专用解析或使用常规 DNS");
    form->addWidget(label("支持 IP、system、HTTPS 和 TLS。Mihomo 每栏最多 8 个地址，用逗号分隔。"
                          "sing-box 每栏限 1 个。系统 DNS 负责解析加密 DNS 的服务器名。",
                          "muted", true));
    dns->addWidget(fields);
    fields->setVisible(runtime.dnsOverride);
    panel->parentWidget()->setEnabled(!connected());
    dns->parentWidget()->setEnabled(!connected());
    auto* actions = row();
    body->addLayout(actions);
    actions->addWidget(label(connected() ? "断开连接后可保存更改"
                             : running   ? "保存后将重新启动本地内核"
                                         : "保存后下次启动内核时生效",
                             "muted", true),
                       1);
    actions->addWidget(button("撤销修改", [this] { render(Advanced); }, "text", {}, "undoNetwork"));
    auto* apply = button(
        "保存设置",
        [=, this] {
            if (busy || connected())
                return;
            auto next = runtime;
            next.sing = core->currentIndex() == 1;
            next.ipv6 = enable6->isChecked();
            next.dnsOverride = toggle->isChecked();
            next.allowDirectFallback = fallback->isChecked();
            if (next.allowDirectFallback && !runtime.allowDirectFallback &&
                !confirm(this, "允许直连回退", "代理或内核异常时，本机流量可能直接访问网站并暴露公网 IP。继续吗？"))
                return;
            if (next.allowDirectFallback && guardPending) {
                notify("请先主动解除现有网络保护，再保存直连回退设置");
                return;
            }
            try {
                if (next.dnsOverride) {
                    next.servers = ml::parseResolvers(resolvers->text());
                    next.nodeServers = ml::parseResolvers(node->text());
                }
                next = ml::RuntimeOptions::from(next.serialize());
            } catch (const std::exception& e) {
                notify(QString::fromUtf8(e.what()));
                return;
            }
            if (ml::serviceMode::operationPending()) {
                notify("请等待服务操作完成后再保存");
                return;
            }
            const bool service = !network && ml::serviceMode::enabled();
            if (!service && next.sing && next.dnsOverride &&
                (next.servers.size() > 1 || next.nodeServers.size() > 1)) {
                notify("使用 sing-box 时每栏请仅填写一个 DNS 地址");
                return;
            }
            if (!service && next.sing && route == "tun") {
                notify("sing-box 不支持 TUN，请先在连接概览选择系统代理或仅本地端口");
                return;
            }
            if (next == runtime) {
                notify("设置没有变化");
                return;
            }
            if (running &&
                !confirm(this, "应用内核设置", "本地内核会重启，正在使用本地端口的应用可能短暂断开。继续吗？"))
                return;
            auto commit = [this, next] {
                if (!storeRuntime(next))
                    return;
                delays.clear();
                autoInfo.clear();
                log("已保存内核与网络设置");
                if (running)
                    disconnectCore([this] { launch(false); });
                else {
                    render(Advanced);
                    notify("网络设置已保存，下次启动内核生效");
                }
            };
            if (!ready()) {
                commit();
                return;
            }
            auto image = service     ? ml::CoreImage{}
                         : next.sing ? ml::CoreImage{QString::fromLatin1(ml::singBoxVersion), {}, {}}
                                     : installed;
            task(
                [this, next, image, commit] {
                    ml::Engine verifier;
                    verifier.setCore(image);
                    verifier.start(data.files.yaml, port, mode.toStdString(), false,
                                   simple ? Json::object() : data.routing, groupName.toStdString(), true,
                                   simple ? std::set<std::string>{} : excludedNames(terms), unifiedDelay,
                                   data.nodeDns, policy, data.mainGroup, true, next);
                    return commit;
                },
                [this](QString error) { notify("未更改设置和正在运行的内核。" + error); });
        },
        "primary", "Check", "saveNetwork");
    apply->setEnabled(!connected());
    actions->addWidget(apply);
    coreControls(section(body));
}
