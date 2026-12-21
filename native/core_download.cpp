#include "core_download.hpp"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QVersionNumber>
#include <QtEndian>
#include <windows.h>
#include <winhttp.h>
#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <string>
#include <QtZlib/zlib.h>

namespace ml::download {
namespace {
constexpr qint64 maxMetadata = 2 * 1024 * 1024;
constexpr qint64 maxZip = 96 * 1024 * 1024;
constexpr quint32 maxExe = 192 * 1024 * 1024;
constexpr auto stem = "mihomo-windows-amd64-compatible";
constexpr auto assetHost = "release-assets.githubusercontent.com";
constexpr auto networkFailure = "无法连接 GitHub 获取内核更新，请检查网络后重试。";
constexpr auto invalidZip = "内核压缩包格式不符或已损坏，已停止更新。";

void require(bool condition, const char* error) {
    if (!condition)
        throw std::runtime_error(error);
}

bool stable(const QString& version) {
    static const QRegularExpression pattern(R"(\Av(?:0|[1-9][0-9]{0,5})(?:\.(?:0|[1-9][0-9]{0,5})){2}\z)");
    return version.size() <= 21 && pattern.match(version).hasMatch();
}

QString archiveName(const QString& version) {
    return QString::fromLatin1(stem) + "-" + version + ".zip";
}

QString downloadPath(const QString& version) {
    return "/MetaCubeX/mihomo/releases/download/" + version + "/" + archiveName(version);
}

void validate(const Release& release) {
    static const QRegularExpression digest(R"(\A[0-9a-f]{64}\z)");
    require(stable(release.version) && release.url == "https://github.com" + downloadPath(release.version),
            "仅支持 MetaCubeX/mihomo 的官方稳定版下载地址。");
    require(release.size > 0 && release.size <= maxZip, "官方内核压缩包大小无效或超过限制。");
    require(release.sha256.size() == 64 && digest.match(QString::fromLatin1(release.sha256)).hasMatch(),
            "GitHub 未提供有效的内核 SHA-256 校验值。");
}

using Internet = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
Internet checked(HINTERNET handle) {
    require(handle != nullptr, networkFailure);
    return Internet(handle, WinHttpCloseHandle);
}
void option(HINTERNET handle, DWORD key, DWORD value) {
    require(WinHttpSetOption(handle, key, &value, sizeof(value)), networkFailure);
}

QByteArray get(const Release* release, Progress* progress) {
    // Separate, credential-free session. No application, account or subscription
    // headers, automatic redirects, cookies, or Windows integrated authentication.
    auto session = checked(WinHttpOpen(L"MaoLink-Core-Update/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    require(WinHttpSetTimeouts(session.get(), 6000, 8000, 8000, 15000), networkFailure);
    option(session.get(), WINHTTP_OPTION_CONNECT_RETRIES, 1);
    const qint64 limit = release ? release->size : maxMetadata;
    auto host = release ? QStringLiteral("github.com") : QStringLiteral("api.github.com");
    auto path =
        release ? downloadPath(release->version) : QStringLiteral("/repos/MetaCubeX/mihomo/releases/latest");
    QElapsedTimer clock;
    clock.start();
    auto timeout = [&] {
        if (progress)
            progress->checkpoint();
        const auto ms = (release ? 600000 : 30000) - clock.elapsed();
        require(ms > 0, "等待 GitHub 内核更新超时，请稍后重试。");
        return DWORD(std::min<qint64>(ms, 15000));
    };
    for (int hop = 0;; ++hop) {
        timeout();
        auto server =
            checked(WinHttpConnect(session.get(), host.toStdWString().c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
        auto request = checked(WinHttpOpenRequest(server.get(), L"GET", path.toStdWString().c_str(), nullptr,
                                                  WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                  WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE));
        option(request.get(), WINHTTP_OPTION_DISABLE_FEATURE,
               WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION);
        option(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, WINHTTP_OPTION_REDIRECT_POLICY_NEVER);
        option(request.get(), WINHTTP_OPTION_AUTOLOGON_POLICY, WINHTTP_AUTOLOGON_SECURITY_LEVEL_HIGH);
        option(request.get(), WINHTTP_OPTION_MAX_RESPONSE_HEADER_SIZE, 64 * 1024);
        const auto* headers = release ? L"Accept: application/octet-stream\r\nAccept-Encoding: identity\r\n"
                                      : L"Accept: application/vnd.github+json\r\nAccept-Encoding: identity\r\n";
        require(WinHttpSendRequest(request.get(), headers, DWORD(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0),
                networkFailure);
        option(request.get(), WINHTTP_OPTION_RECEIVE_TIMEOUT, timeout());
        require(WinHttpReceiveResponse(request.get(), nullptr), networkFailure);
        DWORD status = 0, bytes = sizeof(status);
        require(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                    WINHTTP_HEADER_NAME_BY_INDEX, &status, &bytes, WINHTTP_NO_HEADER_INDEX),
                networkFailure);
        if (release && hop == 0 &&
            (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)) {
            std::array<wchar_t, 8192> location{};
            bytes = static_cast<DWORD>(sizeof(location));
            require(WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                                        location.data(), &bytes, WINHTTP_NO_HEADER_INDEX),
                    networkFailure);
            path = detail::assetPath(QString::fromWCharArray(location.data(), bytes / sizeof(wchar_t)));
            host = QString::fromLatin1(assetHost);
            continue;
        }
        if (status == 403 || status == 429)
            throw std::runtime_error("GitHub 拒绝请求或已达到访问频率限制，请稍后重试。");
        if (status != 200)
            throw std::runtime_error("GitHub 更新请求失败，HTTP " + std::to_string(status));
        QByteArray result;
        if (release)
            result.reserve(limit);
        std::array<char, 64 * 1024> buffer;
        for (;;) {
            option(request.get(), WINHTTP_OPTION_RECEIVE_TIMEOUT, timeout());
            DWORD count = 0;
            require(WinHttpReadData(request.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count),
                    networkFailure);
            if (!count)
                break;
            require(result.size() + count <= limit, "GitHub 更新数据超过预期大小，已停止接收。");
            result.append(buffer.data(), count);
            if (progress && release)
                progress->percent = int(100 * result.size() / limit);
        }
        return result;
    }
}

// Only read the one fixed member in memory. Reject general ZIP features such
// as split/ZIP64 archives, data descriptors, file links and additional records.
quint16 field16(const QByteArray& bytes, qsizetype offset) {
    require(offset >= 0 && offset <= bytes.size() - 2, invalidZip);
    return qFromLittleEndian<quint16>(bytes.constData() + offset);
}
quint32 field32(const QByteArray& bytes, qsizetype offset) {
    require(offset >= 0 && offset <= bytes.size() - 4, invalidZip);
    return qFromLittleEndian<quint32>(bytes.constData() + offset);
}

QByteArray extract(const QByteArray& zip) {
    const auto end = zip.size() - 22;
    require(end >= 76 && field32(zip, end) == 0x06054b50 && field32(zip, end + 4) == 0 &&
                field16(zip, end + 8) == 1 && field16(zip, end + 10) == 1 && field16(zip, end + 20) == 0,
            invalidZip);
    const qsizetype central = field32(zip, end + 16);
    require(central >= 30 && central + 46 <= end && central + field32(zip, end + 12) == end &&
                field32(zip, central) == 0x02014b50 && field16(zip, central + 34) == 0 &&
                field32(zip, central + 42) == 0 && field32(zip, 0) == 0x04034b50,
            invalidZip);
    const auto name = QByteArray(stem) + ".exe";
    const auto attrs = field32(zip, central + 38);
    const auto kind = (attrs >> 16) & 0170000;
    require((kind == 0 || kind == 0100000) && !(attrs & 0x10) && field16(zip, central + 28) == name.size() &&
                field16(zip, central + 32) == 0 &&
                central + 46 + name.size() + field16(zip, central + 30) == end &&
                field16(zip, 26) == name.size() && zip.mid(30, name.size()) == name &&
                zip.mid(central + 46, name.size()) == name,
            "压缩包必须仅包含官方 Windows x64 兼容版内核。");
    const auto expectedCrc = field32(zip, 14);
    const auto compressed = field32(zip, 18);
    const auto size = field32(zip, 22);
    const auto data = 30 + name.size() + field16(zip, 28);
    require((field16(zip, 6) & ~0x0806) == 0 && field16(zip, 8) == 8 &&
                zip.mid(4, 22) == zip.mid(central + 6, 22) && compressed > 0 && data + compressed == central &&
                size >= 256 && size <= maxExe,
            invalidZip);

    // Qt's bundled zlib is exported by Qt6Core. Fix the output capacity before
    // inflate, then verify both byte counts, the end marker and the member CRC.
    QByteArray exe(size, Qt::Uninitialized);
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(zip.constData() + data));
    stream.avail_in = compressed;
    stream.next_out = reinterpret_cast<Bytef*>(exe.data());
    stream.avail_out = size;
    require(inflateInit2(&stream, -MAX_WBITS) == Z_OK, "无法初始化内核解压器。");
    const auto result = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    require(result == Z_STREAM_END && stream.total_out == size && stream.total_in == compressed &&
                crc32(0, reinterpret_cast<const Bytef*>(exe.constData()), size) == expectedCrc,
            invalidZip);
    const qsizetype pe = field32(exe, 0x3c);
    require(field16(exe, 0) == IMAGE_DOS_SIGNATURE && pe >= 64 && pe + 26 <= exe.size() &&
                field32(exe, pe) == IMAGE_NT_SIGNATURE && field16(exe, pe + 4) == IMAGE_FILE_MACHINE_AMD64 &&
                (field16(exe, pe + 22) & (IMAGE_FILE_DLL | IMAGE_FILE_EXECUTABLE_IMAGE)) ==
                    IMAGE_FILE_EXECUTABLE_IMAGE &&
                field16(exe, pe + 24) == IMAGE_NT_OPTIONAL_HDR64_MAGIC,
            "下载的内核不是 Windows x64 可执行程序。");
    return exe;
}
} // namespace

namespace detail {
Release parseRelease(const QByteArray& body) {
    require(!body.isEmpty() && body.size() <= maxMetadata, "GitHub 版本信息大小无效。");
    const auto response = QJsonDocument::fromJson(body).object();
    const auto version = response.value("tag_name").toString();
    require(response.value("draft").toBool(true) == false && response.value("prerelease").toBool(true) == false &&
                stable(version),
            "GitHub 未返回可用的 Mihomo 稳定版本。");
    Release release;
    for (const auto& item : response.value("assets").toArray()) {
        const auto asset = item.toObject();
        if (asset.value("name").toString() != archiveName(version))
            continue;
        require(release.version.isEmpty() && asset.value("state").toString() == "uploaded",
                "GitHub 上的目标内核文件不唯一或未上传完成。");
        const auto digest = asset.value("digest").toString().toLatin1();
        require(digest.startsWith("sha256:"), "GitHub 未提供内核文件的 SHA-256 校验值。");
        release = {version, asset.value("browser_download_url").toString(), digest.mid(7),
                   asset.value("size").toInteger(-1)};
    }
    require(!release.version.isEmpty(), "未找到适用于 Windows x64 的 Mihomo 兼容版。");
    validate(release);
    return release;
}

QString assetPath(const QString& location) {
    // GitHub's signed release redirect for repository ID 369178935 (MetaCubeX/mihomo).
    // Preserve the encoded query verbatim without ever logging its temporary credentials.
    static const auto prefix = "https://" + QString::fromLatin1(assetHost);
    static const QRegularExpression route(
        R"(\A/github-production-release-asset/369178935/[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}\?[\x21-\x7e]+\z)");
    const auto path = location.mid(prefix.size());
    require(location.size() <= 8192 && location.startsWith(prefix) && !location.contains('#') &&
                !location.contains('\\') && route.match(path).hasMatch(),
            "GitHub 内核下载跳转地址不受信任。");
    return path;
}

QByteArray unpack(const Release& release, const QByteArray& zip) {
    validate(release);
    require(zip.size() == release.size, "内核压缩包大小与 GitHub 记录不符。");
    require(QCryptographicHash::hash(zip, QCryptographicHash::Sha256).toHex() == release.sha256,
            "内核压缩包 SHA-256 与 GitHub 记录不符。");
    return extract(zip);
}
} // namespace detail

void Progress::checkpoint() const {
    require(!cancelled, "已取消内核更新");
}

Release latest(Progress* progress) {
    return detail::parseRelease(get(nullptr, progress));
}

QByteArray fetch(const Release& release, Progress* progress) {
    validate(release);
    if (progress)
        progress->percent = 0;
    return detail::unpack(release, get(&release, progress));
}

bool newer(const QString& candidate, const QString& installed) {
    return stable(candidate) && stable(installed) &&
           QVersionNumber::fromString(candidate.mid(1)) > QVersionNumber::fromString(installed.mid(1));
}
} // namespace ml::download
