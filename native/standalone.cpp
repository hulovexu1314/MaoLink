#include "standalone.hpp"
#include "standalone_data.hpp"

#include <QDir>
#include <QSaveFile>
#include <QUuid>
#include <windows.h>
#include <bcrypt.h>
#include <compressapi.h>

#include <array>
#include <memory>
#include <vector>

namespace standalone {
namespace {
using bundle::File;

struct Close {
    void operator()(HANDLE h) const {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};
using Handle = std::unique_ptr<void, Close>;

std::wstring nativePath(const QString& path) {
    return L"\\\\?\\" + QDir::toNativeSeparators(path).toStdWString();
}

// Check every component before descending and keep its name pinned until all
// replacements finish. Creating the whole tree in one call could follow a junction.
class Directories {
    std::vector<Handle> locked;

    bool lock(const QString& path) {
        const auto native = nativePath(path);
        auto open = [&] {
            return CreateFileW(native.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                               nullptr);
        };
        Handle dir(open());
        if (dir.get() == INVALID_HANDLE_VALUE) {
            if (GetLastError() != ERROR_FILE_NOT_FOUND ||
                (!CreateDirectoryW(native.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS))
                return false;
            dir.reset(open());
        }
        BY_HANDLE_FILE_INFORMATION info{};
        if (dir.get() == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(dir.get(), &info) ||
            !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
            return false;
        locked.emplace_back(std::move(dir));
        return true;
    }

  public:
    bool create(const QString& root) {
        if (root.size() <= 3 || root.mid(1, 2) != ":/" || root.indexOf(':', 2) >= 0)
            return false;
        auto current = root.left(2);
        for (const auto& part : root.mid(3).split('/')) {
            if (part.isEmpty() || part.endsWith('.') || part.endsWith(' '))
                return false;
            current += '/' + part;
            if (!lock(current))
                return false;
        }
        return lock(root + "/core") && lock(root + "/licenses");
    }
};

enum class State { Ready, Replace, Unsafe };

State inspect(const QString& path, const File& file) {
    Handle input(CreateFileW(nativePath(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (input.get() == INVALID_HANDLE_VALUE)
        return GetLastError() == ERROR_FILE_NOT_FOUND ? State::Replace : State::Unsafe;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(input.get(), &info) ||
        info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
        return State::Unsafe;
    if (info.nFileSizeHigh || info.nFileSizeLow != file.size)
        return State::Replace;
    BCRYPT_HASH_HANDLE raw{};
    if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &raw, nullptr, 0, nullptr, 0, 0) != 0)
        return State::Unsafe;
    std::unique_ptr<std::remove_pointer_t<BCRYPT_HASH_HANDLE>, decltype(&BCryptDestroyHash)> hash(
        raw, BCryptDestroyHash);
    std::array<BYTE, 65536> buffer;
    for (;;) {
        DWORD count{};
        if (!ReadFile(input.get(), buffer.data(), DWORD(buffer.size()), &count, nullptr))
            return State::Unsafe;
        if (!count)
            break;
        if (BCryptHashData(raw, buffer.data(), count, 0) != 0)
            return State::Unsafe;
    }
    std::array<BYTE, 32> result{};
    if (BCryptFinishHash(raw, result.data(), ULONG(result.size()), 0) != 0)
        return State::Unsafe;
    return QByteArray(reinterpret_cast<const char*>(result.data()), result.size()).toHex() == file.sha256
               ? State::Ready
               : State::Replace;
}

bool restore(const QString& target, const File& file) {
    auto descriptor = FindResourceW(nullptr, MAKEINTRESOURCEW(file.id), MAKEINTRESOURCEW(10));
    if (!descriptor || SizeofResource(nullptr, descriptor) != file.packed)
        return false;
    auto resource = LoadResource(nullptr, descriptor);
    auto packed = resource ? LockResource(resource) : nullptr;
    DECOMPRESSOR_HANDLE decoder{};
    if (!packed || !CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &decoder))
        return false;
    std::unique_ptr<std::remove_pointer_t<DECOMPRESSOR_HANDLE>, decltype(&CloseDecompressor)> owner(
        decoder, CloseDecompressor);
    QByteArray bytes(file.size, Qt::Uninitialized);
    SIZE_T count{};
    if (!Decompress(decoder, packed, file.packed, bytes.data(), file.size, &count) || count != file.size)
        return false;

    // QSaveFile resolves existing symlinks. Stage under a fresh name, verify
    // the actual bytes on disk and rename over the destination without following it.
    const auto staged = target + '.' + QUuid::createUuid().toString(QUuid::Id128) + ".tmp";
    const auto from = nativePath(staged), to = nativePath(target);
    QSaveFile output(staged);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit())
        return false;
    if (inspect(staged, file) == State::Ready &&
        MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return true;
    DeleteFileW(from.c_str());
    // Another instance may already have published and opened the same file.
    return inspect(target, file) == State::Ready;
}
} // namespace

bool prepare(const QString& root, QString* error) {
    if (error)
        error->clear();
    try {
        const auto dir = QDir::cleanPath(QDir::fromNativeSeparators(root));
        Directories directories;
        if (!directories.create(dir)) {
            if (error)
                *error = "无法创建本机组件目录，请检查目录权限，避免使用符号链接或目录联接。";
            return false;
        }
        for (const auto& file : bundle::files) {
            const auto name = QString::fromLatin1(file.path);
            const auto target = dir + '/' + name;
            const auto state = inspect(target, file);
            if (state == State::Ready || (state == State::Replace && restore(target, file)))
                continue;
            if (error)
                *error = QString("无法解压或校验 %1，请检查文件权限、磁盘空间和程序完整性。").arg(name);
            return false;
        }
        return true;
    } catch (...) {
        if (error)
            *error = "无法准备内置组件，请检查可用内存和磁盘空间。";
        return false;
    }
}
} // namespace standalone
