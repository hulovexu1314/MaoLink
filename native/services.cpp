#include "services.hpp"
#include "service_link.hpp"
#include "account.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QStyle>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
using Json = nlohmann::json;
using Keys = std::initializer_list<const char*>;
using Handler = std::function<void(const Json&)>;
using Failure = std::function<void(QString)>;
using Action = std::function<void()>;

const Json emptyValue;
const Json emptyList = Json::array();

const Json& get(const Json& obj, Keys keys) {
    for (const auto key : keys) {
        const auto it = obj.find(key);
        if (it != obj.end() && !it->is_null() && *it != "")
            return *it;
    }
    return emptyValue;
}
const Json& dataOf(const Json& reply) {
    const auto& data = get(reply, {"data"});
    return data.is_null() ? reply : data;
}
const Json& listOf(const Json& data, Keys keys) {
    if (data.is_array())
        return data;
    for (auto key : keys) {
        const auto& a = get(data, {key});
        if (a.is_array())
            return a;
    }
    for (auto key : {"list", "rows", "data", "items"}) {
        const auto& a = get(data, {key});
        if (a.is_array())
            return a;
    }
    return emptyList;
}
QString raw(const Json& v, int max = 180) {
    if (v.is_number())
        return QString::fromStdString(v.dump());
    if (!v.is_string())
        return {};
    const auto& s = v.get_ref<const std::string&>();
    return QString::fromUtf8(s.data(), std::min<qsizetype>(qsizetype(s.size()), 4 * max)).left(max);
}
QString safe(QString s) {
    static const QRegularExpression secrets(
        R"((?:Bearer\s+\S+|(?:token|password|passwd|secret|authorization)\s*[=:]\s*[^\s&#]+))",
        QRegularExpression::CaseInsensitiveOption);
    return s.replace(secrets, "••••");
}
QString text(const Json& data, Keys keys, const QString& fallback = {}) {
    const QString value = safe(raw(get(data, keys))).trimmed();
    return value.isEmpty() ? fallback : value;
}
QString plainBody(const Json& value) {
    // Never pass service content to a rich-text renderer or load remote resources.
    QString s = raw(value, 50000);
    static const QRegularExpression scripts(R"(<(script|style)\b[^>]*>.*?</\1\s*>)",
                                            QRegularExpression::CaseInsensitiveOption |
                                                QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression breaks(R"(<br\s*/?>|</(?:p|div|li|h[1-6])>)",
                                           QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression tags(R"(<[^<>]{1,1024}>)");
    static const QRegularExpression gap(R"(\n{3,})");
    s.remove(scripts)
        .replace(breaks, "\n")
        .remove(tags)
        .replace("&nbsp;", " ")
        .replace("&amp;", "&")
        .replace("&lt;", "<")
        .replace("&gt;", ">")
        .replace("&quot;", "\"")
        .replace(gap, "\n\n");
    return safe(s.trimmed());
}
QString idOf(const Json& obj, Keys keys) {
    const QString id = raw(get(obj, keys), 257);
    if (id.size() > 256 || id.isEmpty() || id != safe(id))
        return {};
    for (auto c : id)
        if (!c.isPrint() || c.isSpace())
            return {};
    return id;
}
bool yes(const Json& value) {
    return value == true || value == 1 || value == "1" || value == "true";
}
bool no(const Json& value) {
    return value == false || value == 0 || value == "0" || value == "false";
}
QString dateOf(const Json& value, bool time = false) {
    const auto v = raw(value, 50);
    bool numeric = false;
    qint64 t = v.toLongLong(&numeric);
    if (numeric && (t <= 0 || t > 253402300799999LL))
        return {};
    if (numeric && t < 1000000000000LL)
        t *= 1000;
    auto dt = numeric ? QDateTime::fromMSecsSinceEpoch(t) : QDateTime::fromString(v, Qt::ISODate);
    if (!dt.isValid())
        dt = QDateTime::fromString(v, "yyyy-MM-dd HH:mm:ss");
    return dt.toLocalTime().toString(time ? "yyyy-MM-dd HH:mm" : "yyyy-MM-dd");
}
QString joined(QStringList labels) {
    labels.removeAll(QString());
    return labels.join("   ·   ");
}
QString money(const Json& amount) {
    bool ok = false;
    double cents = raw(amount).toDouble(&ok);
    return ok && std::isfinite(cents) ? "¥" + QString::number(cents / 100, 'f', 2) : "—";
}
constexpr std::pair<const char*, const char*> periods[] = {
    {"month_price", "月付"},     {"quarter_price", "季付"},    {"half_year_price", "半年付"},
    {"year_price", "年付"},      {"two_year_price", "两年付"}, {"three_year_price", "三年付"},
    {"onetime_price", "一次性"}, {"reset_price", "重置流量"},  {"monthly", "月付"},
    {"quarterly", "季付"},       {"half_yearly", "半年付"},    {"yearly", "年付"},
    {"two_yearly", "两年付"},    {"three_yearly", "三年付"},   {"onetime", "一次性"},
    {"res", "重置流量"}};

QLabel* label(QBoxLayout* box, const QString& s, const char* role = "muted") {
    auto* result = new QLabel;
    const bool inlineRow = box->direction() == QBoxLayout::LeftToRight;
    const bool leading = inlineRow && box->count() == 0 && qstrcmp(role, "servicePill") != 0;
    result->setTextFormat(Qt::PlainText);
    result->setText(s);
    result->setProperty("role", role);
    result->setWordWrap(!inlineRow || leading);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    result->setSizePolicy(leading ? QSizePolicy::Expanding : QSizePolicy::Preferred, QSizePolicy::Preferred);
    if (leading)
        result->setMinimumWidth(80);
    box->addWidget(result, leading ? 100 : 0);
    return result;
}
void pill(QBoxLayout* box, const QString& s) {
    auto* p = label(box, s, "servicePill");
    p->setWordWrap(false);
    p->setMaximumWidth(210);
    p->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
}
QPushButton* button(QBoxLayout* box, const QString& caption, Action action, const char* role = "subtle") {
    auto* b = new QPushButton(QString(caption).replace("&", "&&"));
    b->setProperty("role", role);
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    QObject::connect(b, &QPushButton::clicked, b, std::move(action));
    box->addWidget(b);
    return b;
}
QHBoxLayout* row(QBoxLayout* box) {
    auto* result = new QHBoxLayout;
    result->setSpacing(10);
    box->addLayout(result);
    return result;
}
QVBoxLayout* makeCard() {
    auto* frame = new QFrame;
    frame->setProperty("role", "card");
    auto* c = new QVBoxLayout(frame);
    c->setContentsMargins(20, 18, 20, 18);
    c->setSpacing(12);
    return c;
}
QVBoxLayout* card(QBoxLayout* box) {
    auto* result = makeCard();
    box->addWidget(result->parentWidget());
    return result;
}
QLineEdit* input(QBoxLayout* box, const QString& prompt) {
    auto* line = new QLineEdit;
    line->setMaxLength(150);
    line->setPlaceholderText(prompt);
    line->setClearButtonEnabled(true);
    box->addWidget(line, 1);
    return line;
}
QComboBox* combo(QBoxLayout* box) {
    auto* c = new QComboBox;
    c->setMinimumContentsLength(8);
    c->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->addWidget(c);
    return c;
}
using account::linkOf;

class Services final : public QWidget {
    ServiceCall call;
    QButtonGroup* tabs;
    QLabel* status;
    QWidget* page = nullptr;
    QVBoxLayout* root;
    QVBoxLayout* body = nullptr;
    unsigned generation = 0;
    bool writing = false;

    void info(QString s, bool failure = false) {
        if (status->property("failure").toBool() != failure) {
            status->setProperty("failure", failure);
            status->style()->unpolish(status);
            status->style()->polish(status);
        }
        status->setText(safe(s.left(280)));
        status->show();
    }
    bool confirm(const QString& msg) {
        const auto title = tabs->buttons().isEmpty() ? "MaoLink · 我的设备" : "MaoLink · 服务中心";
        QMessageBox box(QMessageBox::Question, title, {}, QMessageBox::Yes | QMessageBox::No, this);
        box.setTextFormat(Qt::PlainText);
        box.setText(msg);
        box.setDefaultButton(QMessageBox::No);
        box.button(QMessageBox::Yes)->setText("确认");
        box.button(QMessageBox::No)->setText("取消");
        return box.exec() == QMessageBox::Yes;
    }
    void open(const QUrl& url) {
        if (url.isEmpty())
            return info("服务商未提供有效的 HTTPS 地址。", true);
        if (!confirm("将在浏览器中打开 " + url.authority() + "，请确认该网站可信。"))
            return;
        if (!QDesktopServices::openUrl(url))
            info("无法打开默认浏览器。", true);
    }
    void request(const std::string& op, Json params, Handler done, Failure fail = {}) {
        // A tab change invalidates pending callbacks, including secondary requests
        // for payment options or withdrawal methods.
        const QPointer<Services> self(this);
        const unsigned current = generation;
        auto error = [self, current, fail](QString reason) {
            if (!self || current != self->generation)
                return;
            if (fail)
                fail(safe(reason.left(240)));
            else
                self->info(reason, true);
        };
        try {
            call(
                op, std::move(params),
                [self, current, done = std::move(done), error](Json payload) {
                    if (!self || current != self->generation)
                        return;
                    try {
                        done(payload);
                    } catch (const Json::exception&) {
                        error("无法读取服务端返回的内容。");
                    }
                },
                error);
        } catch (const std::exception&) {
            error("请求失败，请检查网络或重新登录。");
        }
    }
    void change(const std::string& op, Json params, const QString& question, Handler done,
                Action verifyOnFailure = {}) {
        if (writing || !confirm(question))
            return;
        writing = true;
        setEnabled(false);
        info("正在提交…");
        auto unlock = [this] {
            setEnabled(true);
            writing = false;
            status->hide();
        };
        request(
            op, std::move(params),
            [done, unlock](const Json& result) {
                unlock();
                done(result);
            },
            [this, unlock, verifyOnFailure](const QString& s) {
                unlock();
                if (verifyOnFailure)
                    verifyOnFailure();
                else
                    info(s, true);
            });
    }
    void reset(const std::string& op) {
        ++generation;
        status->hide();
        if (page) {
            root->removeWidget(page);
            page->hide();
            page->deleteLater();
        }
        page = new QWidget;
        if (op == "deviceList")
            page->setObjectName("maolinkDevices");
        body = new QVBoxLayout(page);
        body->setContentsMargins(0, 0, 0, 0);
        body->setSpacing(14);
        body->setAlignment(Qt::AlignTop);
        root->addWidget(page);
        for (auto* tab : tabs->buttons())
            if (tab->objectName() == QString::fromStdString(op))
                tab->setChecked(true);
    }
    void empty(const QString& s) {
        auto* note = label(card(body), s);
        note->setAlignment(Qt::AlignCenter);
        note->setMinimumHeight(72);
    }
    void back(QBoxLayout* box, const QString& title, const std::string& op) {
        button(box, title, [this, op] { load(op); });
    }
    enum class VerifyOrder { None, Creation, Cancellation };
    void load(std::string op, Json params = Json::object(), VerifyOrder verify = VerifyOrder::None);
    void render(const std::string& op, const Json& payload, const Json& params);
    void articles(const Json& payload);
    void plans(const Json& payload);
    void orders(const Json& payload);
    void orderDetail(const Json& payload, const QString& trade);
    void invites(const Json& payload);
    void inviteDetails(const Json& payload);
    void devices(const Json& payload);
    void history(const Json& payload);

  public:
    Services(QWidget* parent, ServiceCall callback, std::string initial)
        : QWidget(parent), call(std::move(callback)), tabs(new QButtonGroup(this)), root(new QVBoxLayout(this)) {
        setObjectName("maolinkServices");
        root->setContentsMargins(0, 0, 0, 18);
        root->setAlignment(Qt::AlignTop);
        root->setSpacing(16);
        if (initial != "deviceList") {
            auto* strip = new QFrame;
            strip->setObjectName("serviceTabs");
            auto* buttons = new QHBoxLayout(strip);
            buttons->setSpacing(5);
            buttons->setContentsMargins(5, 5, 5, 5);
            constexpr std::pair<const char*, const char*> nav[] = {
                {"notice", "公告"}, {"plans", "套餐"}, {"orders", "订单"}, {"invites", "邀请与佣金"}};
            bool valid = false;
            for (auto [op, name] : nav) {
                auto* tab = button(buttons, name, [this, op] { load(op); }, "serviceTab");
                tab->setCheckable(true);
                tab->setObjectName(op);
                tabs->addButton(tab);
                if (initial == op)
                    valid = true;
            }
            if (!valid)
                initial = "notice";
            root->addWidget(strip, 0, Qt::AlignLeft);
        }
        status = label(root, "", "serviceStatus");
        status->hide();
        load(std::move(initial));
    }
};

void Services::load(std::string op, Json params, VerifyOrder verify) {
    if (writing)
        return;
    auto group = op;
    if (op == "alert" || op == "version")
        group = "notice";
    if (op == "detail")
        group = "orders";
    if (op == "inviteList")
        group = "invites";
    if (op == "deviceHistory")
        group = "deviceList";
    reset(group);
    if (op == "notice" || op == "alert" || op == "version") {
        auto* head = row(body);
        label(head, op == "notice" ? "服务动态" : op == "alert" ? "服务消息" : "版本消息", "h3");
        head->addStretch();
        if (op == "notice") {
            back(head, "服务消息", "alert");
            back(head, "查看上游版本", "version");
        } else
            back(head, "返回公告", "notice");
    } else if (op == "plans") {
        auto* head = row(body);
        label(head, "金额按分换算为人民币，付款前请核对收银台的实际金额。");
        head->addStretch();
        button(head, "网页商店", [this] {
            change("storeRedirect", Json::object(), "向服务商申请一次性商店登录链接？", [this](const Json& reply) {
                const auto& d = dataOf(reply);
                auto link = linkOf(d.is_string() ? d : get(d, {"url", "redirect_url", "link"}));
                if (link.isEmpty())
                    link = linkOf(get(reply, {"url", "redirect_url", "link"}));
                open(link);
            });
        });
    }
    auto* wait = label(body, "正在加载…");
    request(
        op, params,
        [this, op, params, wait, verify](const Json& reply) {
            wait->hide();
            render(op, reply, params);
            if (verify != VerifyOrder::None) {
                const auto& payload = dataOf(reply);
                const auto& nested = get(payload, {"order"});
                const auto& order = nested.is_null() ? payload : nested;
                const auto& state = get(order, {"status"});
                const auto requested = idOf(params, {"trade_no"});
                const bool matches = !requested.isEmpty() && idOf(order, {"trade_no"}) == requested;
                const bool cancelled = state == 2 || state == "2";
                if (verify == VerifyOrder::Cancellation) {
                    const bool ok = matches && cancelled;
                    info(ok ? "订单已取消。" : "尚未确认订单已取消，请查询订单最新状态。", !ok);
                } else {
                    const bool ok = matches && !cancelled;
                    info(ok ? "订单已创建。" : "尚未确认订单创建结果，请查询订单最新状态。", !ok);
                }
            }
        },
        [this, group, op, params, wait, verify](QString reason) {
            wait->hide();
            auto* c = card(body);
            label(c, verify == VerifyOrder::Cancellation ? "暂时无法确认取消结果，请重试查询"
                     : verify == VerifyOrder::Creation ? "暂时无法确认创建结果，请重试查询，避免重复下单"
                                                       : "暂时无法加载", "h3");
            label(c, reason);
            auto* controls = row(c);
            button(controls, "重试", [this, op, params, verify] { load(op, params, verify); });
            if (group != op)
                back(controls, "返回列表", group);
            controls->addStretch();
        });
}

void Services::render(const std::string& op, const Json& reply, const Json& params) {
    const auto& payload = dataOf(reply);
    if (op == "version") {
        const auto& nested = get(payload, {"windows", "win"});
        const auto& item = nested.is_null() ? payload : nested;
        auto* c = card(body);
        auto* head = row(c);
        label(head, "猫猫云 Windows 版本消息", "h3");
        head->addStretch();
        const QString version = text(item, {"version", "new_version", "latest_version", "version_name"},
                                     text(reply, {"version", "new_version", "latest_version"}));
        if (!version.isEmpty())
            pill(head, version);
        label(c, "仅查询原客户端的版本信息，不会下载或安装更新。");
        auto desc =
            plainBody(get(item, {"content", "description", "update_content", "changelog", "msg", "notice"}));
        if (desc.isEmpty() && linkOf(item).isEmpty())
            desc = plainBody(item);
        if (desc.isEmpty())
            desc = text(reply, {"msg"}, "暂无版本说明。");
        label(c, desc, "paragraph");
    } else if (op == "plans")
        plans(payload);
    else if (op == "orders")
        orders(payload);
    else if (op == "detail")
        orderDetail(payload, idOf(params, {"trade_no"}));
    else if (op == "invites")
        invites(payload);
    else if (op == "inviteList")
        inviteDetails(payload);
    else if (op == "deviceList")
        devices(payload);
    else if (op == "deviceHistory")
        history(payload);
    else
        articles(payload);
}

void Services::articles(const Json& payload) {
    int count = 0;
    auto article = [&](const Json& item) {
        if (count >= 150 || (!item.is_object() && !item.is_string()))
            return;
        auto* c = card(body);
        auto* head = row(c);
        label(head, text(item, {"title", "name"}, "公告"), "strong");
        head->addStretch();
        const QString date = dateOf(get(item, {"updated_at", "created_at"}));
        if (!date.isEmpty())
            label(head, date);
        auto* section = new QWidget;
        auto* contents = new QVBoxLayout(section);
        contents->setContentsMargins(0, 4, 0, 0);
        auto description =
            plainBody(item.is_string() ? item : get(item, {"body", "content", "description", "message", "alert"}));
        const auto url = linkOf(get(item, {"url", "link"}));
        const bool external =
            !url.isEmpty() &&
            !url.query(QUrl::FullyDecoded)
                 .contains(QRegularExpression("(password|token)=", QRegularExpression::CaseInsensitiveOption));
        label(contents, description.isEmpty() ? "暂无正文" : description, "paragraph");
        if (external) {
            auto* actions = row(contents);
            button(actions, "在浏览器中打开 · " + url.host().left(44), [this, url] { open(url); });
            actions->addStretch();
        }
        c->addWidget(section);
        auto* toggle = button(head, "展开", [] {}, "text");
        toggle->setCheckable(true);
        connect(toggle, &QPushButton::toggled, section, [section, toggle](bool expanded) {
            section->setVisible(expanded);
            toggle->setText(expanded ? "收起" : "展开");
        });
        section->hide();
        toggle->setChecked(count == 0);
        ++count;
    };
    auto append = [&](const Json& items) {
        for (const auto& item : items) {
            if (count >= 150)
                break;
            const auto& children = listOf(item, {"children", "articles"});
            if (children.empty())
                article(item);
            else
                for (const auto& child : children) {
                    if (count >= 150)
                        break;
                    article(child);
                }
        }
    };
    const auto& rows = listOf(payload, {"notice", "notices", "articles", "alerts"});
    append(rows);
    if (!count && payload.is_object()) {
        const auto& nested = get(payload, {"article"});
        if (nested.is_object())
            article(nested);
        else if (!get(payload, {"title", "content", "body", "alert", "message"}).is_null())
            article(payload);
        else
            for (const auto& a : payload)
                if (a.is_array())
                    append(a);
    } else if (!count && payload.is_string())
        article(payload);
    if (!count)
        empty("暂时没有消息");
}

void Services::plans(const Json& payload) {
    const auto& rows = listOf(payload, {"plans", "shop", "products"});
    if (rows.empty())
        return empty("暂无可购买套餐");
    auto* grid = new QGridLayout;
    grid->setSpacing(14);
    body->addLayout(grid);
    body->addStretch();
    int n = 0;
    for (const auto& plan : rows) {
        if (n >= 80)
            break;
        const auto id = idOf(plan, {"id", "plan_id"});
        const QString name = text(plan, {"name", "title"}, "套餐");
        const auto& nested = get(plan, {"prices"});
        const auto& prices = nested.is_object() ? nested : plan;
        auto* c = makeCard();
        grid->addWidget(c->parentWidget(), n / 2, n % 2);
        ++n;
        auto* head = row(c);
        label(head, name, "h3");
        head->addStretch();
        const auto allowance = text(plan, {"transfer_enable"});
        if (!allowance.isEmpty())
            pill(head, allowance + " GB");
        const QString description = plainBody(get(plan, {"content", "description"}));
        if (!description.isEmpty())
            label(c, description, "paragraph");
        c->addStretch();
        if (id.isEmpty()) {
            label(c, "当前套餐不可订购。");
            continue;
        }
        auto* field = label(c, "计费周期");
        auto* period = combo(c);
        for (const auto& [key, caption] : periods) {
            const auto& price = get(prices, {key});
            const QString amount = money(price);
            if (amount != "—" && raw(price).toDouble() >= 0)
                period->addItem(QString(caption) + "   " + amount, key);
        }
        if (!period->count()) {
            field->setText("没有可选的计费周期");
            period->hide();
            continue;
        }
        auto* validation = row(c);
        auto* code = input(validation, "优惠码（选填）");
        auto* note = label(c, "");
        note->hide();
        connect(code, &QLineEdit::textChanged, note, &QLabel::hide);
        button(validation, "验证", [this, id, code, note] {
            note->hide();
            const auto value = code->text().trimmed();
            if (value.isEmpty())
                return info("请先输入优惠码。", true);
            request("coupon", {{"code", value.toStdString()}, {"plan_id", id.toStdString()}},
                    [value, code, note](const Json&) {
                        if (code->text().trimmed() != value)
                            return;
                        note->setText("优惠码已验证，实际抵扣请查看订单。");
                        note->show();
                    });
        });
        button(
            c, "创建订单",
            [this, id, name, code, period] {
                const auto value = code->text().trimmed();
                Json p = {{"period", period->currentData().toString().toStdString()},
                          {"plan_id", id.toStdString()},
                          {"coupon_code", value.toStdString()}};
                QString msg = "确认创建订单？\n" + name + " · " + period->currentText();
                if (!value.isEmpty())
                    msg += "\n已填写优惠码。";
                change("save", p, msg + "\n创建后请核对订单金额，尚不会发起支付。", [this](const Json& reply) {
                    const auto trade = account::createdOrderNumber(reply);
                    if (trade.empty())
                        return info("未取得有效订单号，请先查询订单，避免重复提交。", true);
                    load("detail", {{"trade_no", trade}}, VerifyOrder::Creation);
                });
            },
            "primary");
    }
}

QString orderTitle(const Json& order) {
    return text(get(order, {"plan"}), {"name"}, text(order, {"plan_name", "name"}, "套餐订单"));
}
QString orderStatus(const Json& order) {
    auto custom = text(order, {"status_text"});
    if (!custom.isEmpty())
        return custom;
    static const QStringList states = {"待支付", "开通中", "已取消", "已完成", "已折抵"};
    bool ok = false;
    const int status = raw(get(order, {"status"})).toInt(&ok);
    return ok && status >= 0 && status < states.size() ? states[status] : "状态待确认";
}
QString orderInfo(const Json& order) {
    QString period = text(order, {"period"});
    for (const auto& [key, caption] : periods)
        if (period == key) {
            period = caption;
            break;
        }
    return joined({dateOf(get(order, {"created_at"})), period});
}
void Services::orders(const Json& payload) {
    const auto& list = listOf(payload, {"orders"});
    if (list.empty())
        return empty("暂无订单");
    int count = 0;
    for (const auto& order : list) {
        if (++count > 160)
            break;
        const QString trade = idOf(order, {"trade_no"});
        auto* c = card(body);
        auto* head = row(c);
        label(head, orderTitle(order), "h3");
        head->addStretch();
        pill(head, orderStatus(order));
        label(c, joined({trade, orderInfo(order)}));
        auto* tail = row(c);
        label(tail, money(get(order, {"total_amount"})), "amount");
        tail->addStretch();
        if (!trade.isEmpty())
            button(tail, "查看详情", [this, trade] { load("detail", {{"trade_no", trade.toStdString()}}); });
    }
}
void Services::orderDetail(const Json& payload, const QString& trade) {
    const auto& nested = get(payload, {"order"});
    const auto& order = nested.is_null() ? payload : nested;
    if (!order.is_object() || trade.isEmpty() ||
        (order.contains("trade_no") && idOf(order, {"trade_no"}) != trade)) {
        empty("订单详情与所选订单不匹配。");
        back(body, "返回订单列表", "orders");
        return;
    }
    const QString title = orderTitle(order);
    const QString price = money(get(order, {"total_amount"}));
    const Json params{{"trade_no", trade.toStdString()}};
    auto* c = card(body);
    auto* head = row(c);
    label(head, title, "h3");
    head->addStretch();
    pill(head, orderStatus(order));
    label(c, "订单号  " + trade);
    label(c, orderInfo(order));
    auto* sum = row(c);
    label(sum, "应付金额", "strong");
    sum->addStretch();
    label(sum, price, "amount");
    const auto& discount = get(order, {"discount_amount"});
    if (raw(discount).toDouble() > 0)
        label(c, "已优惠  " + money(discount));
    auto* controls = row(body);
    back(controls, "返回订单列表", "orders");
    controls->addStretch();
    button(controls, "查询支付结果", [this, params] {
        request("payStatus", params, [this, params](const Json&) { load("detail", params); });
    });
    if (get(order, {"status"}) != 0 && get(order, {"status"}) != "0")
        return;
    button(
        controls, "取消订单",
        [this, params, trade] {
            // A lost or contradictory reply is inconclusive. Query this
            // order once, never repeat the cancellation automatically.
            auto verify = [this, params] { load("detail", params, VerifyOrder::Cancellation); };
            change("cancel", params, "确认取消订单 " + trade + "？",
                   [verify](const Json&) { verify(); }, verify);
        },
        "danger");
    if (price == "—" || raw(get(order, {"total_amount"})).toDouble() < 0) {
        label(c, "订单金额尚未确认。");
        return;
    }
    auto* note = label(c, "正在获取支付方式…");
    request(
        "payments", Json::object(),
        [this, c, note, trade, price, title](const Json& response) {
            auto* methods = combo(c);
            for (const auto& method : listOf(dataOf(response), {"methods", "payments", "payment_methods"})) {
                if (methods->count() == 100)
                    break;
                const auto id = idOf(method, {"id"});
                if (!id.isEmpty())
                    methods->addItem(text(method, {"name", "payment"}, "支付渠道 " + id), id);
            }
            if (methods->count() == 0) {
                methods->hide();
                note->setText("暂无可用支付方式。");
                return;
            }
            note->setText("支付方式");
            auto* actions = row(c);
            auto* pay = new QPushButton("发起结账");
            pay->setProperty("role", "primary");
            pay->setCursor(Qt::PointingHandCursor);
            actions->addWidget(pay);
            connect(pay, &QPushButton::clicked, pay, [this, actions, pay, methods, title, price, trade] {
                const auto id = methods->currentData().toString();
                const QString prompt = "确认发起结账？\n" + joined({title, price, methods->currentText()}) +
                                       "\n订单号 " + trade + "\n此操作可能使用账户余额。";
                change("checkout", {{"trade_no", trade.toStdString()}, {"method", id.toStdString()}}, prompt,
                       [this, actions, pay, methods](const Json& reply) {
                           pay->hide();
                           methods->setEnabled(false);
                           const auto& d = dataOf(reply);
                           auto url = linkOf(d.is_string() ? d : get(d, {"url", "pay_url"}));
                           if (url.isEmpty())
                               url = linkOf(get(reply, {"url", "pay_url"}));
                           if (url.isEmpty())
                               label(actions, "已提交结账，请查询支付结果。");
                           else
                               button(
                                   actions, "打开收银台 · " + url.host().left(44), [this, url] { open(url); },
                                   "primary");
                       });
            });
        },
        [note](const QString& reason) { note->setText("支付方式加载失败。" + reason); });
}

QStringList withdrawalMethods(const Json& payload) {
    const auto& methods = get(payload, {"withdraw_methods", "commission_withdraw_method",
                                        "commission_withdraw_methods", "withdraw_method"});
    QStringList choices;
    if (methods.is_array()) {
        for (const auto& item : methods) {
            if (choices.size() == 100)
                break;
            auto name = text(item, {"name"}, safe(raw(item))).trimmed();
            if (!name.isEmpty())
                choices.push_back(name);
        }
    } else {
        for (const auto& name : safe(raw(methods, 1000)).split(QRegularExpression("[,，]"), Qt::SkipEmptyParts))
            if (!name.trimmed().isEmpty())
                choices.push_back(name.trimmed());
    }
    choices.removeDuplicates();
    return choices;
}
void Services::invites(const Json& payload) {
    auto* top = row(body);
    auto* invite = card(top);
    auto* head = row(invite);
    label(head, "邀请码", "h3");
    head->addStretch();
    button(head, "生成邀请码", [this] {
        change("newInvite", Json::object(), "确认生成新的邀请码？", [this](const Json&) {
            load("invites");
            info("已生成邀请码。");
        });
    });
    int codeCount = 0;
    auto addCode = [&](const Json& item) {
        const auto code = text(item, {"code", "invite_code"}, raw(item));
        static const QRegularExpression valid("^[A-Za-z0-9_-]{1,80}$");
        if (!valid.match(code).hasMatch())
            return;
        ++codeCount;
        auto* line = row(invite);
        label(line, code, "strong");
        line->addStretch();
        button(line, "复制", [this, code] {
            QApplication::clipboard()->setText(code);
            info("邀请码已复制。");
        });
    };
    for (const auto& item : listOf(payload, {"codes", "invite_codes"})) {
        if (codeCount >= 30)
            break;
        addCode(item);
    }
    if (!codeCount)
        addCode(get(payload, {"invite_code", "code"}));
    if (!codeCount)
        label(invite, "暂无邀请码");
    invite->addStretch();

    auto* stats = card(top);
    auto* title = row(stats);
    label(title, "邀请与佣金", "h3");
    title->addStretch();
    back(title, "查看明细", "inviteList");
    const auto& values = get(payload, {"stat", "stats"});
    auto stat = [&](QString name, const char* key, size_t index) {
        const auto& v = get(payload, {key});
        const auto& n = v.is_null() && values.is_array() && index < values.size() ? values[index] : v;
        auto* line = row(stats);
        label(line, name);
        line->addStretch();
        label(line, index ? money(n) : n.is_null() ? "—" : safe(raw(n)), index == 4 ? "amount" : "strong");
    };
    stat("已邀请人数", "invite_count", 0);
    stat("待确认佣金", "pending_commission", 2);
    stat("可用佣金", "commission_balance", 4);
    stats->addStretch();
    top->setStretch(0, 1);
    top->setStretch(1, 1);

    auto* transfer = card(body);
    label(transfer, "佣金划转", "h3");
    label(transfer, "输入服务商要求的整数金额。请先确认金额单位，提交时原样发送。");
    auto* line = row(transfer);
    auto* amount = input(line, "输入划转金额");
    button(
        line, "划至账户余额",
        [this, amount] {
            const auto number = amount->text().trimmed();
            if (!QRegularExpression("^[1-9][0-9]{0,8}$").match(number).hasMatch())
                return info("请输入正整数。", true);
            change("transfer", {{"transfer_amount", number.toStdString()}},
                   "确认将佣金划至账户余额？\n提交的金额值为 " + number +
                       "。请先向服务商确认单位，操作后可能无法撤销。",
                   [this](const Json&) {
                       load("invites");
                       info("已提交划转。");
                   });
        },
        "primary");

    auto* withdraw = card(body);
    label(withdraw, "佣金提现", "h3");
    label(withdraw, "提现方式");
    auto* method = combo(withdraw);
    method->setEditable(true);
    method->lineEdit()->setMaxLength(150);
    method->lineEdit()->setPlaceholderText("按服务商要求填写提现方式");
    const auto fill = [method](const QStringList& choices) {
        if (!choices.isEmpty() && method->currentText().trimmed().isEmpty()) {
            method->setEditable(false);
            method->addItems(choices);
        }
    };
    const auto choices = withdrawalMethods(payload);
    if (!choices.isEmpty())
        fill(choices);
    else
        request(
            "config", Json::object(), [fill](const Json& reply) { fill(withdrawalMethods(dataOf(reply))); },
            [](QString) { /* The manual input remains usable. */ });
    label(withdraw, "收款账户");
    auto* account = input(withdraw, "填写对应的收款账户");
    auto* tail = row(withdraw);
    tail->addStretch();
    button(tail, "申请提现", [this, account, method] {
        const auto target = account->text().trimmed();
        const auto choice = method->currentText().trimmed();
        if (choice.isEmpty() || target.isEmpty())
            return info("请填写提现方式与收款账户。", true);
        const QString suffix = target.size() > 4 ? target.right(4) : "••••";
        change("withdraw", {{"withdraw_method", choice.toStdString()}, {"withdraw_account", target.toStdString()}},
               "确认提交提现申请？\n提现方式 " + safe(choice) + "，收款账户尾号 " + suffix +
                   "。\n金额及手续费按服务商的提现规则计算。",
               [this, account](const Json&) {
                   account->clear();
                   load("invites");
                   info("提现申请已提交。");
               });
    });
}
void Services::inviteDetails(const Json& payload) {
    auto* c = card(body);
    auto* head = row(c);
    label(head, "邀请明细", "h3");
    head->addStretch();
    back(head, "返回", "invites");
    const auto& rows = listOf(payload, {"details", "invites", "records"});
    if (rows.empty())
        label(c, "暂无明细");
    int n = 0;
    for (const auto& item : rows) {
        if (++n > 150)
            break;
        auto* line = row(c);
        const auto date = dateOf(get(item, {"created_at", "createdAt"}));
        label(line, date.isEmpty() ? "佣金记录" : date);
        line->addStretch();
        label(line, money(get(item, {"get_amount", "commission_amount", "commission", "amount"})), "strong");
    }
}

void Services::devices(const Json& payload) {
    const auto& list = listOf(payload, {"devices"});
    auto* header = row(body);
    label(header, "已登录设备", "h3");
    header->addStretch();
    const auto active = text(payload, {"active_devices"});
    const auto limit = text(payload, {"max_devices"});
    if (!active.isEmpty())
        label(header, "活跃 " + active);
    if (!limit.isEmpty())
        label(header, "上限 " + limit);
    back(header, "刷新列表", "deviceList");
    const bool manageable = !no(get(payload, {"device_manage"}));
    if (!manageable)
        label(body, "服务商当前未开放设备管理。");
    if (list.empty())
        return empty("暂无设备记录");
    int n = 0;
    for (const auto& device : list) {
        if (++n > 200)
            break;
        const auto id = idOf(device, {"id"});
        const bool current = yes(get(device, {"is_current", "current", "is_self"}));
        const auto name =
            text(device, {"device_name", "name", "device_model", "model"}, "设备 " + QString::number(n));
        const auto& online = get(device, {"online", "is_online"});
        const auto& connected = get(device, {"connected", "is_connected"});
        auto* c = card(body);
        auto* head = row(c);
        label(head, name, "h3");
        head->addStretch();
        if (current)
            pill(head, "本机");
        if (yes(online) || no(online))
            pill(head, yes(online) ? "在线" : "离线");
        if (yes(connected) || no(connected))
            pill(head, yes(connected) ? "已连接" : "未连接");
        const auto model = text(device, {"device_model", "model"});
        const auto detail = joined({text(device, {"device_platform", "platform"}),
                                    text(device, {"device_os_version", "os_version"}),
                                    model == name ? QString() : model, text(device, {"app_version", "version"})});
        if (!detail.isEmpty())
            label(c, detail);
        auto* actions = row(c);
        const auto last = dateOf(get(device, {"last_seen_at", "last_seen", "last_active_at", "last_heartbeat_at",
                                              "updated_at", "created_at"}),
                                 true);
        if (!last.isEmpty())
            label(actions, "最近活动  " + last);
        actions->addStretch();
        if (id.isEmpty())
            continue;
        Json params{{"id", id.toStdString()}};
        button(actions, "设备历史", [this, params] { load("deviceHistory", params); });
        if (!current && manageable && !no(get(device, {"can_kick"}))) {
            button(
                actions, "移除设备",
                [this, params, name, last, detail] {
                    change("deviceKick", params,
                           "确认从账号中移除设备「" + name + "」？\n" + joined({detail, last}) +
                               "\n此设备可能会断开连接，并需要重新登录。",
                           [this](const Json&) {
                               load("deviceList");
                               info("已提交设备移除请求。");
                           });
                },
                "danger");
        }
    }
}
void Services::history(const Json& payload) {
    auto* c = card(body);
    auto* head = row(c);
    label(head, "设备历史", "h3");
    head->addStretch();
    back(head, "返回设备列表", "deviceList");
    const auto& records = listOf(payload, {"history", "histories", "records", "logs", "events"});
    if (records.empty())
        label(c, "暂无历史记录");
    int n = 0;
    for (const auto& record : records) {
        if (++n > 250)
            break;
        auto* line = row(c);
        const auto time =
            dateOf(get(record, {"created_at", "time", "timestamp", "login_at", "last_seen_at"}), true);
        label(line, time.isEmpty() ? "活动记录" : time);
        line->addStretch();
        const auto desc =
            joined({text(record, {"event", "action", "type", "status", "message"}, safe(raw(record))),
                    text(record, {"location", "region", "city"}), text(record, {"app_version"})});
        label(line, desc.isEmpty() ? "—" : desc, "strong");
    }
}
} // namespace

QWidget* makeServices(QWidget* parent, ServiceCall call, std::string initial) {
    return new Services(parent, std::move(call), std::move(initial));
}
