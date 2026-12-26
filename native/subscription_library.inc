// Included by subscriptions.cpp to reuse its title validation and projection.
struct SubscriptionLibrary {
    using Store = ml::VersionStore;
    static Store store(const Window& w) {
        // A test transport must never access a real user profile.
        if (w.network && w.testProfilePath.isEmpty())
            return {};
        return {w.profilePath() + ".versions"};
    }
    static bool haveAccountNodes(const Window& w) {
        return w.loggedIn() && (w.accountSource ? w.ready() : !w.cachedAccount.archive.isEmpty());
    }
    static void save(Window& w, Entry item, bool manual) {
        if (w.ending || w.profileBlocked || (manual && w.busy))
            return;
        const auto path = store(w);
        if (path.path.isEmpty())
            return;
        w.task([&w, path, item = std::move(item), manual, rules = Store::settings(w.policy), terms = w.terms] {
            path.save(item, rules, terms, manual);
            return [&w, manual] {
                if (manual)
                    w.notify("已加密保存到「备份与历史」");
            };
        }, [&w, manual](QString error) {
            w.log("订阅备份保存失败", Window::Level::Warning);
            w.notify(manual ? "无法备份。" + error : "订阅已更新，上一个版本未能保存到历史。");
        }, manual);
    }
    static void backup(Window& w, int index) {
        if (index < 0 || index >= w.subscriptions.size() || w.busy || w.subscriptionRefreshPending)
            return w.notify("请等待订阅更新完成");
        if (!ui::confirm(&w, "备份此订阅",
                 "将节点、分组、规则、服务分流、选线与排除词加密保存在本机。备份不含登录会话、订阅地址或落地代理。"
                 "删除订阅后备份仍保留，最多 10 份。"))
            return;
        try {
            if (index == w.activeSubscription)
                w.rememberSubscription();
            save(w, w.subscriptions.at(index), true);
        } catch (...) {
            w.notify("无法创建备份，请检查本机配置和目录权限");
        }
    }
    // By default merge and restore append a new local entry. Only an explicit
    // re-merge can replace a saved snapshot, after validating its selection.
    static void add(Window& w, std::function<Entry()> build, int replace = -1) {
        if (w.busy || w.ending || w.profileBlocked)
            return;
        auto testRoot = !w.network ? QString{} : w.testProfilePath.isEmpty() ? QDir::tempPath()
                                                                           : QFileInfo(w.testProfilePath).absolutePath();
        w.task([&w, build = std::move(build), core = w.chosenCore(), port = w.port, opts = w.runtime, policy = w.policy,
                terms = w.terms, unified = w.unifiedDelay, testRoot, replace]() mutable {
            auto item = build();
            if (replace < 0)
                item.libraryId = QUuid::createUuid().toString(QUuid::Id128);
            item.updated = QDateTime::currentMSecsSinceEpoch();
            item.snapshot = true;
            auto profile = item.open();
            ml::Engine verifier;
            if (!testRoot.isEmpty())
                verifier.setTestCoreHome(testRoot.toStdWString());
            verifier.setCore(core);
            verifier.start(profile.files.yaml, port, "rule", false, item.simple ? Json::object() : profile.routing,
                           item.group.toStdString(), true, filteredNames(profile,terms,item.simple), unified, {},
                           policy, {}, true, opts);
            return [&w, item = std::move(item), profile = std::move(profile), replace]() mutable {
                auto next = w.subscriptions;
                if (replace >= 0) {
                    const auto before = next.value(replace);
                    if (before.libraryId != item.libraryId || before.mergedFrom != item.mergedFrom ||
                        (replace == w.activeSubscription && w.connected()))
                        return w.notify("订阅状态已改变，未覆盖原快照");
                    if (before.archive == item.archive)
                        return w.notify("来源节点未发生变化");
                    next[replace] = std::move(item);
                    if (replace == w.activeSubscription) {
                        if (!w.applySubscription(std::move(next),replace,std::move(profile),true,false))
                            return;
                    } else if (!w.saveSubscriptions(std::move(next),w.activeSubscription))
                        return;
                    save(w,before,false);
                    if (w.page == Window::Profile)
                        w.render(Window::Profile);
                    return w.notify("已按本机最新来源重新合并");
                }
                item.name = uniqueTitle(next, item.name);
                const int count = item.count;
                next.append(std::move(item));
                if (!w.saveSubscriptions(std::move(next), w.activeSubscription))
                    return;
                if (w.page == Window::Profile)
                    w.render(Window::Profile);
                w.notify(QString("已创建独立快照，含 %1 个节点。可在订阅列表切换。").arg(count));
            };
        });
    }
    static Entry merged(const QList<Entry>& sources, const QString& title) {
        ml::SnapshotBuilder builder;
        for (const auto& item : sources) {
            const auto profile = item.open();
            builder.add(Json::parse(profile.files.yaml));
        }
        account::Result result;
        result.files = builder.finish(true);
        result.source = "snapshot";
        Entry output;
        output.name = title;
        output.snapshot = true;
        for (const auto& source : sources) {
            if (source.name.isEmpty()) {
                output.mergedFrom.clear(); // Never follow a different future account login.
                break;
            }
            output.mergedFrom << source.libraryId;
        }
        output.capture(result);
        return output;
    }
    static void refresh(Window& w,int index) {
        if (w.busy || w.subscriptionRefreshPending)
            return w.notify("请等待订阅更新完成");
        if (w.connected() && w.activeSubscription == index)
            return w.notify("请先断开连接，再更新当前合并快照");
        if (!ui::confirm(&w,"重新合并","将按原来选择的本机来源重新生成快照。请先更新各来源，合并不会访问订阅地址。"
                                 "校验成功后更新快照，有变更时保留旧版本。"))
            return;
        try {
            w.rememberSubscription();
            auto target = w.subscriptions.at(index);
            QList<Entry> entries;
            QSet<QString> used{target.libraryId};
            for (const auto& key : target.mergedFrom) {
                const auto it = std::find_if(w.subscriptions.cbegin(),w.subscriptions.cend(),
                                             [&](const Entry& e) { return e.libraryId == key; });
                if (it == w.subscriptions.cend() || used.contains(key) || entries.size() >= 20)
                    return w.notify("合并来源已移除或不可用，已保留快照。请重新选择来源合并");
                entries << *it;
                used.insert(key);
            }
            add(w,[entries = std::move(entries), target]() mutable {
                auto next = merged(entries,target.name);
                if (target.pinned && !target.choice.isEmpty() && !target.automatic) {
                    auto node = [&](const Entry& e) {
                        const auto cfg = Json::parse(e.open().files.yaml);
                        for (const auto& item : cfg.at("proxies"))
                            if (item.at("name") == target.choice.toStdString())
                                return Json(item);
                        return Json{};
                    };
                    const auto before = node(target);
                    if (before.is_null() || before != node(next))
                        throw std::runtime_error("所选节点已更改或移除，已保留快照。请改选其他节点或另建合并订阅");
                }
                target.archive = std::move(next.archive);
                target.count = next.count;
                return target;
            },index);
        } catch (...) {
            w.notify("无法读取本机配置，已保留合并快照");
        }
    }
    static void merge(Window& w) {
        if (w.busy || w.subscriptionRefreshPending)
            return w.notify("请等待订阅更新完成");
        QDialog dialog(&w);
        dialog.setWindowTitle("合并订阅");
        auto layout = ui::column(&dialog, 12, 18, 18);
        layout->addWidget(ui::label("选择 2 至 20 份订阅", "h3"));
        auto list = new QListWidget;
        list->setObjectName("mergeSourceList");
        layout->addWidget(list);
        auto source = [&](QString name, int count) {
            auto row = new QListWidgetItem(name + QString("  ·  %1 个节点").arg(count), list);
            row->setCheckState(Qt::Unchecked);
        };
        for (const auto& item : w.subscriptions)
            source(item.name, item.count);
        if (haveAccountNodes(w))
            source("猫猫云", w.accountSource ? w.data.files.count : w.cachedAccount.count);
        auto title = ui::input("快照名称", {}, "合并节点");
        title->setMaxLength(64);
        title->setObjectName("mergeSnapshotName");
        layout->addWidget(title);
        layout->addWidget(ui::label("完全相同的节点去重，重名节点自动编号。只复制节点，不保留原分组、规则、账号 DNS 或订阅地址。"
                                  "只选普通订阅时可手动重新合并。含账号的快照不会关联账号，退出账号后仍保留所选节点及凭据。", "muted", true));
        auto bottom = ui::row();
        layout->addLayout(bottom);
        auto error = ui::label("", "warning", true);
        bottom->addWidget(error,1);
        bottom->addWidget(ui::button("取消", [&] { dialog.reject(); }));
        QList<int> selected;
        bottom->addWidget(ui::button("生成快照", [&] {
            selected.clear();
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->checkState() == Qt::Checked)
                    selected << i;
            if (selected.size() < 2 || selected.size() > 20)
                return error->setText("请选择 2 至 20 份订阅");
            if (title->text().simplified().isEmpty() || looksLikeAddress(title->text()))
                return error->setText("名称不能为空或包含链接");
            dialog.accept();
        }, "primary", {}, "createMergedSnapshot"));
        dialog.resize(510,450);
        if (dialog.exec() != QDialog::Accepted || w.ending)
            return;
        try {
            if (selected.contains(w.activeSubscription))
                w.rememberSubscription();
            QList<Entry> entries;
            for (int index : selected) {
                if (index < w.subscriptions.size())
                    entries << w.subscriptions.at(index);
                else if (w.accountSource) {
                    Entry account;
                    account.capture(w.data);
                    entries << account;
                } else {
                    auto cached = w.cachedAccount;
                    cached.name.clear();
                    entries << cached;
                }
            }
            add(w, [entries = std::move(entries), name = title->text().simplified()] { return merged(entries, name); });
        } catch (...) {
            w.notify("无法读取所选配置，原订阅已保留");
        }
    }
    enum Action { Copy = 1, Rules, Services, Terms, Remove };
    static void manage(Window& w, Store path, const QList<Store::Row>& records) {
        if (records.isEmpty())
            return w.notify("暂无备份。请展开普通订阅并点「备份」。配置更新时会自动保存旧版本。");
        QDialog dialog(&w);
        dialog.setWindowTitle("本机备份与历史");
        auto layout = ui::column(&dialog, 12, 18, 18);
        layout->addWidget(ui::label("恢复为独立副本可保留当前连接与原订阅。全局自定义规则、服务分流和排除词可单独恢复。"
                                   "每个来源保留最近 3 个旧版本，全局最多 12 份。", "muted", true));
        auto list = new QListWidget;
        list->setObjectName("subscriptionVersions");
        for (const auto& record : records)
            list->addItem(record.caption);
        layout->addWidget(list);
        auto actions = ui::row();
        layout->addLayout(actions);
        actions->addWidget(ui::button("删除备份", [&] { dialog.done(Remove); }, "text", "Trash2"));
        actions->addStretch();
        auto option = [&](QString name, Action action) {
            auto button = ui::button(name, [&,action] { dialog.done(action); }, action == Copy ? "primary" : "subtle");
            actions->addWidget(button);
            QObject::connect(list, &QListWidget::currentRowChanged, button, [&,button](int row) {
                button->setEnabled(row >= 0 && records.at(row).valid);
            });
        };
        option("恢复排除词", Terms);
        option("恢复服务分流", Services);
        option("恢复自定义规则", Rules);
        option("恢复为副本", Copy);
        list->setCurrentRow(0);
        dialog.resize(760,390);
        const int action = dialog.exec();
        if (!action || list->currentRow() < 0 || w.ending)
            return;
        const auto key = records.at(list->currentRow()).key;
        if (action == Copy)
            return add(w,[path,key] {
                auto item = path.load(key).entry;
                item.name = item.name.left(56) + " · 恢复";
                return item;
            });
        if (action == Remove) {
            if (ui::confirm(&w, "删除备份", "此操作无法撤销，原订阅和已恢复的副本不受影响。"))
                w.task([&w,path,key] {
                    path.remove(key);
                    return [&w] { w.notify("已删除备份"); };
                });
            return;
        }
        w.task([&w,path,key,action] {
            auto record = path.load(key);
            return [&w,record = std::move(record),action] {
                if (w.connected())
                    return w.notify("请先断开连接，再恢复全局设置");
                if (action == Terms) {
                    if (ui::confirm(&w, "恢复排除词", QString("用备份中的 %1 个排除词替换当前设置？影响所有订阅。")
                                             .arg(record.excluded.size())))
                        w.setAuto(w.autoOn,record.excluded.join("，"),false);
                } else if (action == Services) {
                    if (!record.rules.contains("services"))
                        return w.notify("此版本未备份服务分流，当前设置不变");
                    if (ui::confirm(&w, "恢复服务分流",
                            QString("用备份中的服务分流替换全部服务设置？其中 %1 类已指定出口，其余跟随订阅。影响所有订阅，自定义规则和落地代理配置不变。")
                                    .arg(record.rules.at("services").size()))) {
                        auto policy = w.policy;
                        policy["services"] = record.rules.at("services");
                        w.savePolicy(std::move(policy),false);
                    }
                } else if (ui::confirm(&w, "恢复自定义规则",
                                QString("用备份中的 %1 条规则及启用状态替换当前自定义规则？影响所有订阅，服务分流和落地代理配置不变。")
                                .arg(record.rules.at("rules").size()))) {
                    auto policy = w.policy;
                    policy["rules"] = record.rules.at("rules");
                    policy["rulesEnabled"] = record.rules.at("rulesEnabled");
                    w.savePolicy(std::move(policy),false);
                }
            };
        });
    }
    static void history(Window& w) {
        try {
            const auto path = store(w);
            if (path.path.isEmpty())
                return;
            w.task([&w,path] {
                auto rows = path.list();
                return [&w,path,rows = std::move(rows)] { manage(w,path,rows); };
            });
        } catch (...) {
            w.notify("无法打开备份目录");
        }
    }
};
