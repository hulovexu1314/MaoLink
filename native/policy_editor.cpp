#include "policy.hpp"
#include "policy_editor.hpp"
#include "widgets.hpp"

#include <algorithm>

namespace ui {
namespace {
using Json = nlohmann::json;
using Save = std::function<void(Json)>;

struct RuleType {
    const char* key;
    const char* title;
    const char* example;
};
constexpr RuleType ruleTypes[] = {{"DOMAIN-SUFFIX", "域名后缀", "example.com"},
                                  {"DOMAIN", "完整域名", "api.example.com"},
                                  {"DOMAIN-KEYWORD", "域名关键词", "example"},
                                  {"IP-CIDR", "IP 或网段", "192.0.2.0/24"},
                                  {"PROCESS-NAME", "程序名", "browser.exe"}};
constexpr RuleType ruleActions[] = {
    {"PROXY", "代理", ""}, {"DIRECT", "直连", ""}, {"REJECT", "拒绝", ""}, {"LANDING", "落地代理", ""}};

QString field(const Json& entry, const char* key) {
    return QString::fromStdString(entry.value(key, ""));
}
bool unavailable(const Json& choice, const QStringList& groups, const Json& endpoints) {
    const auto route = QString::fromStdString(ml::serviceTarget(choice));
    if (route.startsWith("GROUP:"))
        return !groups.contains(route.mid(6));
    if (!route.startsWith("NODE:"))
        return false;
    const auto node = route.mid(5).toStdString();
    return !endpoints.contains(node) || !ml::serviceNodeMatches(choice, endpoints.at(node));
}

// A checkable switch with a visible keyboard focus ring.
class Switch final : public QPushButton {
  public:
    Switch(bool on, const QString& id, const QString& caption) {
        setObjectName(id);
        setAccessibleName(caption);
        setCheckable(true);
        setChecked(on);
        setFixedSize(40, 26);
        setCursor(Qt::PointingHandCursor);
    }
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setOpacity(isEnabled() ? 1 : 0.5);
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QColor("#a59af7"));
            p.drawRoundedRect(QRectF(0.5, 0.5, 39, 25), 12, 12);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(isChecked() ? "#6857ec" : darkMode() ? "#555f7a" : "#bdc4d4"));
        p.drawRoundedRect(QRectF(3, 3, 34, 20), 10, 10);
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(isChecked() ? 19 : 5, 5, 16, 16));
    }
};

class Editor final : public QWidget {
    const bool landing;
    const Json saved;
    Json draft;
    Save save;
    Click test;
    bool canTest;
    int editing = -1;

    QLabel *status = nullptr, *feedback = nullptr, *count = nullptr;
    QPushButton *reset = nullptr, *commit = nullptr, *testButton = nullptr, *create = nullptr, *apply = nullptr,
                *cancel = nullptr;
    QWidget* form = nullptr;
    QScrollArea* list = nullptr;
    QComboBox *kind = nullptr, *target = nullptr;
    QMap<QString, QPushButton*> serviceButtons;
    QStringList groupNames;
    Json nodeEndpoints;
    QLineEdit *value = nullptr, *name = nullptr, *host = nullptr, *port = nullptr, *username = nullptr,
              *password = nullptr;

    const char* enabledKey() const { return landing ? "landingEnabled" : "rulesEnabled"; }
    Json& items() { return draft.at(landing ? "landings" : "rules"); }
    int countEntries() { return int(items().size()); }
    bool pending() const {
        return landing ? !form->isHidden() : editing >= 0 || !value->text().trimmed().isEmpty();
    }
    bool enabled() const { return draft.value(enabledKey(), false); }

    QString selection(const std::string& key, bool& missing) const {
        const auto& services = draft.at("services");
        if (!services.contains(key))
            return {};
        const auto& choice = services.at(key);
        missing = unavailable(choice, groupNames, nodeEndpoints);
        return QString::fromStdString(ml::serviceTarget(choice));
    }
    void refreshServices() {
        for (auto it = serviceButtons.cbegin(); it != serviceButtons.cend(); ++it) {
            const auto key = it.key().toStdString();
            bool missing = false;
            const auto route = selection(key, missing);
            QString description = "跟随订阅";
            for (const auto& action : ruleActions)
                if (route == action.key)
                    description = action.title;
            if (route.startsWith("GROUP:") || route.startsWith("NODE:")) {
                const bool group = route.startsWith("GROUP:");
                const auto outbound = route.mid(group ? 6 : 5);
                description = (missing ? "已失效，拒绝 · " : group ? "组 · " : "节点 · ") + outbound;
            }
            auto* button = it.value();
            button->setText(button->fontMetrics().elidedText(description, Qt::ElideRight, 170).replace("&", "&&"));
            button->setToolTip(description.toHtmlEscaped());
            button->setAccessibleName(description);
        }
    }
    void chooseService(const Json& category) {
        const auto id = category.at("id").get<std::string>();
        bool missing = false;
        const auto selected = selection(id, missing);
        auto* dlg = new QDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->setWindowTitle("服务分流 · " + field(category, "name"));
        dlg->resize(480, 480);
        auto* panel = column(dlg, 10, 18, 16);
        QStringList suffixes;
        for (const auto& item : category.at("domains"))
            suffixes << QString::fromStdString(item.get<std::string>());
        panel->addWidget(label("匹配以下域名及子域名", "strong"));
        panel->addWidget(label(suffixes.join(" · "), "muted", true));
        auto* search = input("搜索代理组或节点", "Search");
        panel->addWidget(search);
        auto* choices = new QListWidget;
        choices->setUniformItemSizes(true);
        panel->addWidget(choices, 1);
        auto add = [&](const QString& title, const QString& route) {
            auto* option = new QListWidgetItem(title, choices);
            option->setData(Qt::UserRole, route);
            option->setToolTip(title.toHtmlEscaped());
            if (!missing && route == selected)
                choices->setCurrentItem(option);
        };
        add("跟随订阅", "");
        for (const auto& action : ruleActions)
            add(action.title, action.key);
        for (const auto& group : groupNames)
            add("组 · " + group, "GROUP:" + group);
        for (const auto& [key, endpoint] : nodeEndpoints.items()) {
            const auto node = QString::fromStdString(key);
            add("节点 · " + node, "NODE:" + node);
        }
        if (!choices->currentItem())
            panel->addWidget(label("原出口已失效，目前将拒绝这类请求。请重新选择。", "warning", true));
        auto* actions = row();
        panel->addLayout(actions);
        actions->addStretch();
        actions->addWidget(button("取消", [dlg] { dlg->reject(); }, "text"));
        auto* ok = button("选择出口", [dlg] { dlg->accept(); }, "primary");
        actions->addWidget(ok);
        ok->setEnabled(choices->currentItem() != nullptr);
        connect(choices, &QListWidget::currentItemChanged, dlg,
                [ok](QListWidgetItem* item) { ok->setEnabled(item && !item->isHidden()); });
        connect(search, &QLineEdit::textChanged, dlg, [choices,ok](const QString& text) {
            for (int i = 0; i < choices->count(); ++i)
                choices->item(i)->setHidden(!choices->item(i)->text().contains(text.trimmed(), Qt::CaseInsensitive));
            ok->setEnabled(choices->currentItem() && !choices->currentItem()->isHidden());
        });
        connect(choices, &QListWidget::itemDoubleClicked, dlg, [dlg] { dlg->accept(); });
        connect(dlg, &QDialog::accepted, this, [this,choices,id] {
            if (!choices->currentItem() || choices->currentItem()->isHidden())
                return;
            auto route = choices->currentItem()->data(Qt::UserRole).toString().toStdString();
            if (route.empty())
                draft["services"].erase(id);
            else if (route.starts_with("NODE:")) {
                const auto binding = ml::serviceEndpointId(nodeEndpoints.at(route.substr(5)));
                if (binding.empty()) {
                    error("无法确认节点地址，请更新订阅或选择其他出口。");
                    return;
                }
                draft["services"][id] = {{"target", route}, {"endpointId", binding}};
            } else
                draft["services"][id] = route;
            refreshServices();
            refresh();
        });
        dlg->open();
    }
    void serviceCard(QVBoxLayout* body) {
        auto* card = surface();
        body->addWidget(card);
        auto* panel = column(card, 10, 16, 14);
        panel->addWidget(label("服务分流", "h3"));
        panel->addWidget(label("按常用域名分流，适用于所有订阅。自定义规则优先，其次是服务分流，最后是订阅规则。"
                               "指定出口失效时拒绝对应请求。点右侧可查看域名和选择出口。", "muted", true));
        for (const auto& entry : ml::serviceCatalog()) {
            panel->addWidget(rule());
            auto* line = row();
            panel->addLayout(line);
            line->addWidget(titleBlock(field(entry, "icon"), field(entry, "name"), field(entry, "examples")), 1);
            const auto key = field(entry, "id");
            auto* choice = button("", [this,entry] { chooseService(entry); }, "subtle", "ChevronDown", "service-" + key);
            choice->setFixedWidth(214);
            serviceButtons[key] = choice;
            line->addWidget(choice);
        }
        refreshServices();
    }

    void error(const QString& text, QWidget* focus = nullptr) {
        feedback->setText(text);
        feedback->show();
        if (focus)
            focus->setFocus();
    }
    void refresh() {
        feedback->hide();
        const bool dirty = pending() || draft != saved;
        setProperty("unsaved", dirty);
        status->setText(dirty ? "有未保存的更改" : enabled() ? "已开启" : "已关闭");
        commit->setEnabled(dirty);
        reset->setEnabled(dirty);
        list->setEnabled(!pending());
        if (landing) {
            create->setEnabled(countEntries() < 20 && !pending());
            testButton->setEnabled(!dirty && enabled() && countEntries() && canTest && bool(test));
            testButton->setToolTip(dirty        ? "请先保存更改"
                                   : !enabled() ? "请先启用并保存落地代理"
                                   : !canTest   ? "请先连接，再测试已选代理"
                                                : "测试已选落地代理");
        } else {
            cancel->setVisible(pending());
            apply->setText(editing >= 0 ? "完成" : "添加");
            apply->setEnabled(editing >= 0 || countEntries() < 200);
        }
    }

    QLineEdit* editor(const QString& id, const QString& placeholder) {
        auto* edit = input(placeholder);
        edit->setObjectName(id);
        edit->setAccessibleName(placeholder);
        edit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        connect(edit, &QLineEdit::textChanged, this, [this] { refresh(); });
        connect(edit, &QLineEdit::returnPressed, this, [this] { applyEntry(); });
        return edit;
    }

    void makeForm(QVBoxLayout* panel) {
        form = new QWidget;
        panel->addWidget(form);
        cancel = button("取消", [this] { clearForm(); }, "text", {}, "formCancel");
        apply = button("完成", [this] { applyEntry(); }, "subtle", {}, landing ? "landingApply" : "ruleApply");
        if (!landing) {
            auto* line = row(form, 6);
            kind = new QComboBox;
            kind->setObjectName("ruleType");
            kind->setFixedWidth(127);
            kind->setAccessibleName("匹配类型");
            target = new QComboBox;
            target->setObjectName("ruleTarget");
            target->setFixedWidth(112);
            target->setAccessibleName("规则目标");
            for (const auto& t : ruleTypes)
                kind->addItem(QString::fromUtf8(t.title), QString::fromLatin1(t.key));
            for (const auto& t : ruleActions)
                target->addItem(QString::fromUtf8(t.title), QString::fromLatin1(t.key));
            value = editor("ruleValue", ruleTypes[0].example);
            value->setAccessibleName("匹配内容");
            connect(kind, &QComboBox::currentIndexChanged, this, [this](int i) {
                if (i >= 0)
                    value->setPlaceholderText(ruleTypes[i].example);
                refresh();
            });
            connect(target, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
            line->addWidget(kind);
            line->addWidget(value, 1);
            line->addWidget(target);
            line->addWidget(cancel);
            line->addWidget(apply);
        } else {
            auto* fields = column(form, 8);
            auto* address = row(nullptr, 8);
            fields->addLayout(address);
            name = editor("landingName", "名称（可选）");
            host = editor("landingServer", "服务器域名或 IP");
            port = editor("landingPort", "端口");
            port->setFixedWidth(90);
            address->addWidget(name, 2);
            address->addWidget(host, 3);
            address->addWidget(port);
            auto* auth = row(nullptr, 8);
            fields->addLayout(auth);
            username = editor("landingUsername", "用户名（可选）");
            password = editor("landingPassword", "密码（可选）");
            password->setEchoMode(QLineEdit::Password);
            auth->addWidget(username, 1);
            auth->addWidget(password, 1);
            auth->addWidget(cancel);
            auth->addWidget(apply);
            form->hide();
        }
    }

    void edit(int index) {
        editing = index;
        if (landing) {
            const auto item = index >= 0 ? items().at(index) : Json::object();
            form->show();
            name->setText(field(item, "name"));
            host->setText(field(item, "server"));
            port->setText(QString::number(item.value("port", 1080)));
            username->setText(field(item, "username"));
            password->setText(field(item, "password"));
            host->setFocus();
        } else {
            const auto& item = items().at(index);
            kind->setCurrentIndex(kind->findData(field(item, "type")));
            target->setCurrentIndex(target->findData(field(item, "target")));
            value->setText(field(item, "value"));
            value->setFocus();
        }
        refresh();
    }
    void clearForm() {
        editing = -1;
        if (landing) {
            form->hide();
            for (auto* input : {name, host, port, username, password})
                input->clear();
        } else {
            value->clear();
        }
        refresh();
    }

    bool applyEntry() {
        if (editing < 0 && countEntries() >= (landing ? 20 : 200)) {
            error(landing ? "最多保存 20 个落地代理。" : "最多保存 200 条自定义规则。");
            return false;
        }
        Json entry;
        if (landing) {
            auto server = host->text().trimmed();
            if (server.startsWith('[') && server.endsWith(']') && server.contains(':'))
                server = server.mid(1, server.size() - 2);
            const auto portValue = port->text().toInt();
            if (!port->text().contains(QRegularExpression("^[0-9]{1,5}$")) || portValue < 1 || portValue > 65535) {
                error("端口应为 1 至 65535 之间的整数。", port);
                return false;
            }
            const auto user = username->text();
            if (!password->text().isEmpty() && user.trimmed().isEmpty()) {
                error("填写密码时也请填写用户名。", username);
                return false;
            }
            entry = {{"name", name->text().trimmed().toStdString()},
                     {"server", server.toStdString()},
                     {"port", portValue},
                     {"username", user.toStdString()},
                     {"password", password->text().toStdString()}};
        } else {
            auto text = value->text().trimmed();
            auto type = kind->currentData().toString();
            entry = {{"type", type.toStdString()},
                     {"value", text.toStdString()},
                     {"target", target->currentData().toString().toStdString()},
                     {"enabled", editing < 0 || items().at(editing).value("enabled", true)}};
        }
        // Validate with the runtime parser. A disabled draft can be prepared
        // before a landing exit is chosen; check that dependency on final save.
        try {
            const auto* key = landing ? "landings" : "rules";
            const auto validated = ml::normalizePolicy({{key, Json::array({entry})}});
            entry = validated.at(key).at(0);
        } catch (const std::runtime_error& e) {
            error(QString::fromUtf8(e.what()), landing ? host : value);
            return false;
        }
        const bool adding = editing < 0;
        if (adding)
            items().push_back(std::move(entry));
        else
            items().at(editing) = std::move(entry);
        clearForm();
        renderList(adding);
        return true;
    }

    void submit() {
        if (pending() && !applyEntry())
            return;
        if (draft == saved || !save)
            return;
        // The adjacent editor may have saved changes since this draft was opened.
        // Validate the merged policy at the point of commit.
        save(draft);
    }
    void remove(int index) {
        items().erase(items().begin() + index);
        if (landing) {
            auto active = draft.value("landingIndex", 0);
            if (index == active) {
                draft["landingEnabled"] = false;
                syncMaster();
                active = 0;
            } else if (index < active) {
                --active;
            }
            draft["landingIndex"] = active;
        }
        renderList();
    }
    void moveRule(int index, int destination) {
        std::swap(items().at(index), items().at(destination));
        renderList();
    }

    QWidget* entryWidget(int i) {
        auto* box = new QWidget;
        auto* line = row(box, 6, 0, 6);
        const auto& item = items().at(i);
        const auto suffix = QString::number(i);
        if (!landing) {
            auto* no = label(QString("%1").arg(i + 1, 2, 10, QChar('0')), "muted");
            no->setFixedWidth(27);
            line->addWidget(no);
            auto* enableItem = new Switch(item.value("enabled", true), "ruleEnabled" + suffix,
                                          QString("启用第 %1 条规则").arg(i + 1));
            connect(enableItem, &QPushButton::clicked, this, [this, i](bool checked) {
                items().at(i)["enabled"] = checked;
                refresh();
            });
            line->addWidget(enableItem);
        }
        QString primary, secondary;
        if (landing) {
            auto address = field(item, "server");
            if (address.contains(':'))
                address = "[" + address + "]";
            address += ":" + QString::number(item.value("port", 1080));
            primary = field(item, "name");
            if (primary.isEmpty())
                primary = address;
            secondary = primary == address ? "SOCKS5" : address;
            auto* choose = button(
                "",
                [this, i] {
                    draft["landingIndex"] = i;
                    renderList();
                },
                "text", draft.value("landingIndex", 0) == i ? "CircleCheck" : "CircleDot",
                "landingChoose" + suffix);
            choose->setFixedWidth(32);
            choose->setAccessibleName("选用 " + primary);
            line->addWidget(choose);
        } else {
            primary = field(item, "value");
            secondary = kind->itemText(kind->findData(field(item, "type")));
        }

        auto* labels = column(nullptr, 2);
        auto* title = label(primary, "strong");
        title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        title->setToolTip(primary.toHtmlEscaped());
        auto* note = label(secondary, "muted");
        note->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        note->setToolTip(secondary.toHtmlEscaped());
        labels->addWidget(title);
        labels->addWidget(note);
        line->addLayout(labels, 1);
        if (landing) {
            if (draft.value("landingIndex", 0) == i)
                line->addWidget(label(enabled() ? "已选用" : "已选", enabled() ? "ok" : "chip"));
            else
                line->addWidget(button(
                    "选用",
                    [this, i] {
                        draft["landingIndex"] = i;
                        renderList();
                    },
                    "text", {}, "landingUse" + suffix));
        } else {
            const auto route = field(item, "target");
            auto* chip = label(target->itemText(target->findData(route)), route == "DIRECT" ? "ok" : "chip");
            chip->setAlignment(Qt::AlignCenter);
            chip->setFixedWidth(78);
            line->addWidget(chip);
            for (int step : {-1, 1}) {
                auto* arrow = button(
                    "", [this, i, step] { moveRule(i, i + step); }, "text", step < 0 ? "ArrowUp" : "ArrowDown",
                    (step < 0 ? "ruleUp" : "ruleDown") + suffix);
                arrow->setFixedSize(30, 28);
                arrow->setEnabled(i + step >= 0 && i + step < countEntries());
                arrow->setToolTip(step < 0 ? "上移" : "下移");
                arrow->setAccessibleName(arrow->toolTip());
                line->addWidget(arrow);
            }
        }
        line->addWidget(button("编辑", [this, i] { edit(i); }, "text", {}, "policyEdit" + suffix));
        auto* del = button("", [this, i] { remove(i); }, "text", "Trash2", "policyDelete" + suffix);
        del->setFixedSize(30, 28);
        del->setToolTip("删除");
        del->setAccessibleName("删除 " + primary);
        line->addWidget(del);
        return box;
    }

    void renderList(bool revealLast = false) {
        const int scroll = list->verticalScrollBar()->value();
        if (auto* previous = list->takeWidget()) {
            previous->hide();
            previous->deleteLater();
        }
        auto* contents = new QWidget;
        auto* rows = column(contents, 0);
        count->setText(QString("%1 / %2").arg(countEntries()).arg(landing ? 20 : 200));
        for (int i = 0; i < countEntries(); ++i) {
            if (i)
                rows->addWidget(rule());
            rows->addWidget(entryWidget(i));
        }
        if (!countEntries()) {
            auto* empty = label(landing ? "还没有落地代理，点击「添加代理」设置 SOCKS5 出口。"
                                        : "还没有规则，请在上方填写匹配条件和目标。",
                                "muted", true);
            empty->setAlignment(Qt::AlignCenter);
            rows->addWidget(empty);
        }
        rows->addStretch();
        list->setWidget(contents);
        contents->setAutoFillBackground(false);
        list->setFixedHeight(std::clamp(rows->sizeHint().height() + 6, 75, 300));
        QTimer::singleShot(0, this, [this, scroll, revealLast] {
            auto* bar = list->verticalScrollBar();
            bar->setValue(revealLast ? bar->maximum() : scroll);
        });
        refresh();
    }

    QPushButton *off = nullptr, *on = nullptr;
    void syncMaster() { (enabled() ? on : off)->setChecked(true); }

  public:
    Editor(Json settings, bool isLanding, Save submitDraft, Click probe = {}, bool testReady = false,
           const QStringList& groups = {}, const Json& endpoints = Json::object())
        : landing(isLanding), saved(std::move(settings)), draft(saved), save(std::move(submitDraft)),
          test(std::move(probe)), canTest(testReady) {
        setObjectName(landing ? "landingEditor" : "ruleEditor");
        auto* body = column(this, 11);
        if (!landing) {
            groupNames = groups;
            nodeEndpoints = endpoints;
            serviceCard(body);
        }
        auto* options = surface("smart");
        body->addWidget(options);
        auto* panel = column(options, 12, 16, 14);
        auto* header = row();
        panel->addLayout(header);
        auto* toggle = segments({"关闭", "开启"}, enabled() ? 1 : 0, [this](int active) {
            draft[enabledKey()] = active == 1;
            if (landing)
                renderList();
            else
                refresh();
        });
        off = static_cast<QPushButton*>(toggle->layout()->itemAt(0)->widget());
        on = static_cast<QPushButton*>(toggle->layout()->itemAt(1)->widget());
        off->setObjectName("policyOff");
        on->setObjectName("policyOn");
        toggle->setFixedWidth(126);
        header->addWidget(
            landing ? titleBlock("Router", "落地代理 · SOCKS5 出口", "先经过所选节点，再经选定的落地代理访问目标。")
                    : titleBlock("Waypoints", "自定义规则", "开关只控制下方规则。保存更改会同时保存服务分流。"),
            1);
        header->addWidget(toggle);
        auto* actionsRow = row(nullptr, 6);
        panel->addLayout(actionsRow);
        status = label("", "muted", true);
        status->setObjectName("policyStatus");
        actionsRow->addWidget(status, 1);
        if (landing) {
            testButton = button(
                "测试连接",
                [this] {
                    if (test && canTest && enabled() && countEntries() && !pending() && draft == saved)
                        test();
                },
                "text", "Activity", "landingTest");
            actionsRow->addWidget(testButton);
        }
        reset = button(
            "撤销更改",
            [this] {
                draft = saved;
                syncMaster();
                refreshServices();
                clearForm();
                renderList();
            },
            "text", {}, "policyReset");
        commit = button("保存更改", [this] { submit(); }, "primary", "Check", "policySave");
        actionsRow->addWidget(reset);
        actionsRow->addWidget(commit);
        feedback = label("", "warning", true);
        feedback->setObjectName("policyError");
        panel->addWidget(feedback);

        auto* card = surface();
        body->addWidget(card);
        auto* content = column(card, 11, 16, 14);
        auto* bar = row();
        content->addLayout(bar);
        bar->addWidget(label(landing ? "落地代理列表" : "规则列表", "h3"));
        count = label("", "muted");
        bar->addWidget(count);
        bar->addStretch();
        if (landing) {
            create = button("添加代理", [this] { edit(-1); }, "subtle", "Plus", "landingAdd");
            bar->addWidget(create);
        }
        list = scrolling(new QWidget);
        list->setObjectName("policyList");
        list->setStyleSheet("QScrollArea#policyList,QScrollArea#policyList>QWidget {background:transparent;}");
        makeForm(content);
        content->addWidget(rule());
        content->addWidget(list);
        renderList();
    }
};
} // namespace

QStringList unavailableServices(const Json& selections, const QStringList& groups, const Json& endpoints) {
    QStringList missing;
    for (const auto& category : ml::serviceCatalog()) {
        const auto key = category.at("id").get<std::string>();
        if (selections.contains(key) && unavailable(selections.at(key), groups, endpoints))
            missing << field(category, "name");
    }
    return missing;
}
QWidget* ruleEditor(const Json& settings, Save save, const QStringList& groups, const Json& endpoints) {
    return new Editor(ml::normalizePolicy(settings), false, std::move(save), {}, false, groups, endpoints);
}
QWidget* landingEditor(const Json& settings, Save save, Click test, bool canTest) {
    return new Editor(ml::normalizePolicy(settings), true, std::move(save), std::move(test), canTest);
}
} // namespace ui
