// Explicit integration test. A private, temporary Mihomo instance only serves
// this process on loopback. No user profile, OS proxy, service or virtual adapter.
#include "loopback_port.hpp"
#include "net_tools.hpp"
#include "service_probe.hpp"
#include <QtWidgets>
#include <windows.h>
#include <iostream>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    app.setApplicationName("MaoLink-LocalTest");
    QStandardPaths::setTestModeEnabled(true);
    if (app.arguments().size() != 2 || app.arguments().last() != "--public-https")
        return 2;
    QTemporaryDir temp;
    if (!temp.isValid())
        return 3;
    int port;
    {
        ml::LoopbackPort available(SOCK_STREAM, 0);
        port = available.port();
    }
    if (port < 1024)
        return 4;
    QFile config(temp.filePath("config.yaml"));
    if (!config.open(QIODevice::WriteOnly))
        return 5;
    config.write("mixed-port: " + QByteArray::number(port) +
        "\nbind-address: 127.0.0.1\nallow-lan: false\nmode: direct\nlog-level: error\nrules:\n  - MATCH,DIRECT\n");
    config.close();
    QProcess core;
    core.setWorkingDirectory(temp.path());
    core.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments* args) { args->flags |= CREATE_NO_WINDOW; });
    core.start(QCoreApplication::applicationDirPath() + "/core/mihomo.exe", {"-d", temp.path(), "-f", config.fileName()});
    if (!core.waitForStarted(6000))
        return 6;
    bool listening = false;
    for (int i = 0; i != 60 && !listening; ++i) {
        if (core.waitForFinished(100))
            return 7;
        ml::LoopbackPort check(SOCK_STREAM, port);
        listening = check.port() == 0;
    }
    auto stop = [&] {
        core.kill();
        core.waitForFinished(5000);
    };
    if (!listening) {
        stop();
        return 8;
    }
    ui::CheckState state{true,true,true,false,false,false,false,false,"direct",1,"Test","DIRECT","test-link"};
    std::unique_ptr<QWidget> page(ui::networkTools(port,true,false,[&]{return state;}));
    page->setAttribute(Qt::WA_DontShowOnScreen);
    page->resize(840,1300);
    page->show();
    auto button = [&](const char* id){return page->findChild<QPushButton*>(id);};
    auto label = [&](const QString& id){return page->findChild<QLabel*>(id)->text();};
    auto wait = [&](auto done, int ms) {
        QElapsedTimer timer;
        timer.start();
        while (!done() && timer.elapsed()<ms) {
            app.processEvents();
            QThread::msleep(10);
        }
        return done();
    };
    auto check = [&](bool diagnostic) {
        button(diagnostic ? "oneClickCheck" : "probeServices")->click();
        auto* inactive = button(diagnostic ? "probeServices" : "oneClickCheck");
        if (!wait([inactive]{return inactive->isEnabled();},32000))
            return false;
        for (int i=diagnostic?6:0;i<(diagnostic?8:6);++i) {
            const auto result=label("serviceResult"+QString::number(i));
            std::cout << ml::probe::targets.at(i).name << " " << result.toStdString() << "\n";
            if (result.isEmpty() || result.contains("…") || result=="—" || result=="已取消")
                return false;
        }
        std::cout << label("checkResult").toStdString() << std::endl;
        return true;
    };
    bool ok = check(true) && check(false);
    state.link = "test-link-changed";
    ok = ok && wait([&]{return label("checkResult").contains("线路已变化");},1800);
    for (int i=0; i<8; ++i)
        ok = ok && label("serviceResult"+QString::number(i))=="—";
    stop();
    if (!ok)
        return 9;
    std::cout << "PASS real Qt controls, loopback Mihomo, WinHTTP results and route invalidation" << std::endl;
    return 0;
}
