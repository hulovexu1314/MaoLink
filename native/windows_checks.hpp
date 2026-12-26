#pragma once
// Offline Windows checks. Use only a temporary update store and loopback sockets.
#include "loopback_port.hpp"
#include "engine.hpp"
#include "package.hpp"
#include "platform.hpp"
#include "service_mode_protocol.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace ml::checks {
static_assert(images::shortName(L"12345678901.exe") && !images::shortName(L"123456789012.exe") &&
              !images::shortName(L"测试.exe") && !images::shortName(L"dir/core.exe"));

inline bool executableNames() {
    using namespace serviceMode::wire;
    const auto desktop = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
    const auto arguments = L"S-1-5-18 " + std::wstring(64, L'a');
    return desktop.compare(QString::fromWCharArray(images::desktop), Qt::CaseInsensitive) == 0 &&
           classifyService(servicePrefix() + arguments) == ServiceImage::Current &&
           classifyService(servicePrefix(legacyHostFile) + arguments) == ServiceImage::Legacy &&
           classifyService(servicePrefix(L"Other.exe") + arguments) == ServiceImage::Unknown &&
           classifyService(L"\"C:\\Other\\MaoLinkSvc.exe\" --service " + arguments) == ServiceImage::Unknown;
}

inline bool updateStore(const QString& root, const std::string& yaml) {
    const auto tag = QStringLiteral("v999.0.0");
    const QByteArray digest(MihomoBackend::digest);
    const auto folder = root + "/mihomo-" + tag + "-" + QString::fromLatin1(digest.left(16));
    const auto legacy = folder + ".exe", expected = folder + "/mihomo.exe";
    if (!QDir().mkpath(root))
        return false;
    local::write(root + "/installed.dpapi", {{"version", tag.toStdString()}, {"digest", digest.toStdString()}});
    QFile bad(legacy);
    if (!bad.open(QIODevice::NewOnly | QIODevice::WriteOnly) || bad.write("invalid") != 7)
        return false;
    bad.close();
    try {
        (void)core::load(root);
        return false;
    } catch (const std::runtime_error&) {
        if (QFile::exists(expected) || !bad.remove())
            return false;
    }
    const auto source = package::root() + "/core/mihomo.exe";
    if (!QFile::copy(source, legacy))
        return false;
    const auto image = core::load(root);
    QFile migrated(image.file);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (image.file != expected || image.tag != tag || image.digest != digest || !QFile::exists(legacy) ||
        !migrated.open(QIODevice::ReadOnly) || !hash.addData(&migrated) || hash.result().toHex() != digest)
        return false;
    migrated.close();
    if (!QFile::remove(legacy) || core::load(root).file != expected)
        return false;
    Engine probe;
    probe.setTestCoreHome(root.toStdWString());
    probe.setCore(image);
    probe.start(yaml, 0);
    if (!probe.running() || probe.udpEndpoints().ipv4 < 1)
        return false;
    probe.stop();
    if (!migrated.open(QIODevice::WriteOnly | QIODevice::Truncate) || migrated.write("changed") != 7)
        return false;
    migrated.close();
    try {
        probe.check(yaml);
        return false;
    } catch (const std::runtime_error& error) {
        if (std::string_view(error.what()).find("校验失败") == std::string_view::npos)
            return false;
    }
    core::reset(root);
    return core::load(root).bundled();
}

inline bool udpConflict(const std::wstring& home, const std::string& yaml) {
    for (int attempt = 0; attempt < 5; ++attempt) {
        LoopbackPort held(SOCK_DGRAM, 0);
        const auto port = held.port();
        if (!port || !LoopbackPort(SOCK_STREAM, port).port())
            continue;
        Engine probe;
        probe.setTestCoreHome(home);
        try {
            probe.start(yaml, port);
            return false;
        } catch (const std::runtime_error& error) {
            if (std::string_view(error.what()).find("UDP") == std::string_view::npos || probe.running())
                return false;
        }
        // Concord allocates SOCKS UDP relays on demand, independently of the TCP port.
        probe.setCore(CoreImage::concord());
        probe.start(yaml, port);
        return probe.running();
    }
    return false;
}
} // namespace ml::checks
