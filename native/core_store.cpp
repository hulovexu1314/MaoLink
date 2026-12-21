#include "core_store.hpp"
#include "core_download.hpp"
#include "engine.hpp"
#include "platform.hpp"
#include "export.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <windows.h>

namespace ml::core {
namespace {
QString manifest(const QString& root) {
    return root + "/installed.dpapi";
}
void require(bool ok, const char* message) {
    if (!ok)
        throw std::runtime_error(message);
}
void checkFolder(const QString& path) {
    const auto flags = GetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str());
    require(flags != INVALID_FILE_ATTRIBUTES && (flags & FILE_ATTRIBUTE_DIRECTORY) &&
                !(flags & FILE_ATTRIBUTE_REPARSE_POINT),
            "内核更新目录无效");
}
CoreImage build(const QString& root, const QString& tag, const QByteArray& digest) {
    static const QRegularExpression hex(R"(\A[0-9a-f]{64}\z)");
    require(download::newer(tag, bundledCoreVersion) && digest.size() == 64 &&
                hex.match(QString::fromLatin1(digest)).hasMatch(),
            "内核版本或校验记录无效");
    return {tag, root + "/mihomo-" + tag + "-" + QString::fromLatin1(digest.left(16)) + ".exe", digest};
}
} // namespace
CoreImage load(const QString& dir) {
    if (!QFile::exists(manifest(dir)))
        return {};
    checkFolder(dir);
    const auto info = local::read(manifest(dir));
    const auto tag = QString::fromStdString(info.at("version").get<std::string>());
    if (tag == bundledCoreVersion || download::newer(bundledCoreVersion, tag))
        return {};
    auto next = build(dir, tag, QByteArray::fromStdString(info.at("digest").get<std::string>()));
    const QFileInfo file(next.file);
    require(file.isFile() && !file.isSymLink() && file.size() > 0 && file.size() <= 192 * 1024 * 1024,
            "更新内核文件缺失或无效");
    // Engine rechecks the complete SHA-256 under a non-writable handle before every launch.
    return next;
}

void reset(const QString& dir) {
    if (QFile::exists(manifest(dir))) {
        checkFolder(dir);
        require(QFile::remove(manifest(dir)), "无法清除内核更新记录，请检查目录权限");
    }
}

namespace detail {
// The executable comes exclusively from the validated release archive.
// Stage, perform an isolated -t check with synthetic data, then atomically switch the manifest.
CoreImage stage(const QString& dir, const QString& tag, const QByteArray& bytes, download::Progress* progress) {
    if (progress)
        progress->checkpoint();
    require(QDir().mkpath(dir), "无法创建内核更新目录");
    checkFolder(dir);
    const auto next = build(dir, tag, QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    QSaveFile file(next.file);
    file.setDirectWriteFallback(false);
    require(!QFileInfo(next.file).isSymLink() && file.open(QIODevice::WriteOnly) &&
                file.write(bytes) == bytes.size() && file.commit(),
            "无法写入新内核，请检查磁盘空间和目录权限");
    ml::Engine probe;
    probe.setCore(next);
    const auto sample = mx::makeFiles(
        mx::Json::array({{{"type", "http"}, {"name", "Check"}, {"server", "127.0.0.1"}, {"port", 12345}}}));
    probe.check(sample.yaml);
    if (progress)
        progress->checkpoint();
    local::write(manifest(dir), {{"version", tag.toStdString()}, {"digest", next.digest.toStdString()}});
    return next;
}
} // namespace detail
CoreImage update(const QString& dir, const CoreImage& installed, download::Progress& progress) {
    const auto release = download::latest(&progress);
    progress.checkpoint();
    if (!download::newer(release.version, installed.version()))
        return installed;
    return detail::stage(dir, release.version, download::fetch(release, &progress), &progress);
}
} // namespace ml::core
