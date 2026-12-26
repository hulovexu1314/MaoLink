// R09. Decode the actual service response, then check the final order-page
// message with the same decoder and a deterministic in-memory transport.
static void transactionRegression() {
    const Json params{{"trade_no", "TEST-123"}, {"code", "test"}, {"plan_id", "1"}, {"period", "month_price"},
                      {"method", "1"}, {"transfer_amount", "1"}, {"withdraw_method", "test"},
                      {"withdraw_account", "fixture"}};
    auto check = [](bool ok, const char* why) {
        if (!ok)
            throw std::runtime_error(why);
    };
    auto reply = [&](const char* op, const char* body, bool accepted) {
        int calls = 0;
        bool success = false;
        try {
            account::service(L"https://test.invalid/", "fixture", op, params,
                             [&](const account::Request&) { ++calls; return std::string(body); });
            success = true;
        } catch (const std::runtime_error&) {
        }
        if (calls != 1 || success != accepted)
            throw std::runtime_error(std::string(op) + " " + body);
    };
    for (auto* body : {R"({"data":"ERROR"})", R"({"data":"FAIL"})", R"({"data":"FaIlEd"})",
                       R"({"code":500,"data":"TEST-123"})", R"({"status":1,"data":{"status":"rejected","trade_no":"TEST-123"}})",
                       R"({"data":{"success":false,"trade_no":"TEST-123"}})", R"({"trade_no":"TEST-123","data":"ERROR"})"})
        reply("save", body, false);
    reply("save", R"({"data":{"order":{"trade_no":"TEST-123","status":0}}})", true);
    reply("save", R"({"data":12345678})", true);
    reply("save", R"({"trade_no":"ABCDEF"})", true);
    reply("save", R"({"trade_no":"fAIl"})", false);
    reply("coupon", R"({"status":1,"valid":false,"data":{}})", false);
    reply("coupon", R"({"status":1,"data":"invalid"})", false);
    reply("coupon", R"({"status":1,"data":{"valid":0}})", false);
    reply("coupon", R"({"data":{"id":7,"code":"test"}})", true);
    reply("coupon", R"({"status":1,"data":{"id":7,"code":"200"}})", false);
    reply("coupon", R"({"data":{"valid":true}})", true);
    for (auto op : {"transfer", "withdraw", "checkout"}) {
        for (auto body : {R"({"data":0})", R"({"status":1,"data":"0"})", R"({"data":{}})",
                          R"({"status":1,"data":{"status":"rejected"}})", R"({"code":500,"data":true})"})
            reply(op, body, false);
        reply(op, R"({"data":true})", true);
        reply(op, R"({"success":true,"data":{"status":1}})", true);
    }
    reply("checkout", R"({"data":{"pay_url":"https://pay.test.invalid/test"}})", true);
    reply("checkout", R"({"data":"https://pay.test.invalid/#/checkout"})", true);
    reply("checkout", R"({"data":"https://pay.test.invalid?order=1"})", true);
    reply("checkout", R"({"data":"http://pay.test.invalid/order"})", false);
    reply("detail", R"({"status":"error","data":{"trade_no":"TEST-123","status":2}})", false);
    reply("detail", R"({"data":{"success":false,"order":{"trade_no":"TEST-123","status":2}}})", false);
    reply("detail", R"({"trade_no":"TEST-123","status":0})", true);
    reply("detail", R"({"status":1,"data":{"order":{"trade_no":"TEST-123","status":"2"}}})", true);
    reply("cancel", R"({"trade_no":"TEST-123","status":2})", true);
    reply("cancel", R"({"trade_no":"OTHER-123","status":2})", false);

    // Keep all modal confirmations off screen and limit automation to this
    // particular test widget. No real payment URL or live client is involved.
    struct Confirm final : QObject {
        QWidget* panel = nullptr;
        bool eventFilter(QObject* target, QEvent* event) override {
            auto* box = qobject_cast<QMessageBox*>(target);
            if (box && box->parentWidget() == panel && event->type() == QEvent::Polish) {
                box->setAttribute(Qt::WA_DontShowOnScreen);
                QTimer::singleShot(0, box, [box] { box->button(QMessageBox::Yes)->click(); });
            }
            return false;
        }
    };
    struct Scenario {
        std::string initial, operation;
        QString button, message;
    };
    const Scenario actions[] = {
        {"orders", "cancel", "取消订单", "订单已取消。"},
        {"plans", "save", "创建订单", "订单已创建。"},
        {"plans", "coupon", "验证", "优惠码已验证"},
        {"orders", "checkout", "发起结账", "已提交结账"},
        {"invites", "transfer", "划至账户余额", "已提交划转"},
        {"invites", "withdraw", "申请提现", "提现申请已提交"}
    };
    for (const auto& scenario : actions) {
        const bool create = scenario.operation == "save", cancel = scenario.operation == "cancel";
        for (bool verified : {false, true}) {
            int writes = 0, queries = 0;
            QWidget host;
            host.setAttribute(Qt::WA_DontShowOnScreen);
            auto call = [&](std::string op, Json args, std::function<void(Json)> ok, std::function<void(QString)> fail) {
                try {
                    auto result = account::service(L"https://test.invalid/", "fixture", op, args,
                        [&](const account::Request&) -> std::string {
                            if (op == "plans")
                                return R"({"data":[{"id":1,"month_price":100}]})";
                            if (op == "orders")
                                return R"({"data":[{"trade_no":"TEST-123","status":0}]})";
                            if (op == "payments")
                                return R"({"data":[{"id":"1","name":"test"}]})";
                            if (op == "invites")
                                return R"({"data":{"withdraw_methods":["test"]}})";
                            if (op == scenario.operation) {
                                ++writes;
                                if (op == "save")
                                    return R"({"data":"TEST-123"})";
                                if (op == "cancel")
                                    return verified ? R"({"trade_no":"TEST-123","status":2})"
                                                    : R"({"status":"error","data":true})";
                                if (verified)
                                    return R"({"data":true})";
                                if (op == "coupon")
                                    return R"({"status":1,"valid":false,"data":{}})";
                                if (op == "withdraw")
                                    return R"({"data":{"status":"rejected"}})";
                                return R"({"data":0})";
                            }
                            if (op == "detail") {
                                ++queries;
                                if (!writes)
                                    return R"({"trade_no":"TEST-123","status":0,"total_amount":100})";
                                if (!verified)
                                    return R"({"status":"error","data":{"trade_no":"TEST-123","status":2}})";
                                return create ? R"({"data":{"trade_no":"TEST-123","status":0}})"
                                              : R"({"data":{"order":{"trade_no":"TEST-123","status":2}}})";
                            }
                            throw std::runtime_error("unexpected request");
                        });
                    ok(std::move(result));
                } catch (const std::runtime_error&) {
                    fail("unconfirmed");
                }
            };
            Confirm confirm;
            auto* panel = makeServices(&host, call, scenario.initial);
            confirm.panel = panel;
            qApp->installEventFilter(&confirm);
            auto click = [&](QString caption) {
                for (auto* b : panel->findChildren<QPushButton*>())
                    if (b->text() == caption && b->isVisibleTo(panel)) {
                        b->click();
                        return;
                    }
                throw std::runtime_error("missing order control");
            };
            if (scenario.initial == "orders")
                click("查看详情");
            for (auto* edit : panel->findChildren<QLineEdit*>())
                if (edit->isVisibleTo(panel))
                    edit->setText(edit->placeholderText() == "输入划转金额" ? "1" : "test");
            click(scenario.button);
            const int expected = int(scenario.initial == "orders") + int(create || cancel);
            check(writes == 1 && queries == expected, "transaction verification request count");
            auto shows = [&](QString message) {
                for (auto* label : panel->findChildren<QLabel*>())
                    if (label->isVisibleTo(panel) && label->text().contains(message))
                        return true;
                return false;
            };
            check(shows(scenario.message) == verified, "incorrect transaction confirmation");
            if (!verified)
                check(shows(create || cancel ? "暂时无法确认" : "unconfirmed"), "missing transaction warning");
            if (!verified && (create || cancel)) {
                click("重试");
                check(writes == 1 && queries == expected + 1, "retry submitted the original operation again");
            }
        }
    }
}
