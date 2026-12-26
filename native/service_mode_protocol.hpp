#pragma once
// Shared, Qt-free primitives. The service has no runtime dependency on the portable Qt directory.
#include "windows_images.hpp"
#include <windows.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ml::serviceMode::wire {
namespace fs = std::filesystem;
using std::string;
using std::wstring;
inline constexpr auto serviceName = L"MaoLinkCore";
inline constexpr auto hostFile = images::service;
// The previous image is recognized only for reporting and explicit removal.
inline constexpr auto legacyHostFile = L"MaoLinkService.exe";
enum class ServiceImage { Unknown, Current, Legacy };
inline constexpr auto pipeName = LR"(\\.\pipe\MaoLinkCore.v1)";
inline constexpr DWORD maxBytes = 24 * 1024 * 1024;
inline constexpr DWORD pipeRights = FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE;

struct Close {
    void operator()(HANDLE h) const noexcept {
        if (h != INVALID_HANDLE_VALUE)
            CloseHandle(h);
    }
};
using Handle = std::unique_ptr<void, Close>;
using Service = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype(&CloseServiceHandle)>;
inline Service service(SC_HANDLE h) {
    return Service(h, CloseServiceHandle);
}

inline void require(bool value, const char* why = "服务通信失败，请检查服务状态并重新连接") {
    if (!value)
        throw std::runtime_error(why);
}
inline fs::path directory() {
    PWSTR path = nullptr;
    require(SUCCEEDED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64, KF_FLAG_DEFAULT, nullptr, &path)));
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> release(path, CoTaskMemFree);
    return fs::path(path) / L"MaoLink Service";
}
inline wstring servicePrefix(const wchar_t* file = hostFile) {
    return L"\"" + (directory() / file).wstring() + L"\" --service ";
}
inline ServiceImage classifyService(std::wstring_view command) {
    if (command.starts_with(servicePrefix()))
        return ServiceImage::Current;
    if (command.starts_with(servicePrefix(legacyHostFile)))
        return ServiceImage::Legacy;
    return ServiceImage::Unknown;
}
inline ServiceImage installedImage(SC_HANDLE svc, wstring* command = nullptr) {
    alignas(QUERY_SERVICE_CONFIGW) BYTE buffer[8192]{};
    DWORD bytes = 0;
    auto p = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer);
    if (!QueryServiceConfigW(svc, p, sizeof(buffer), &bytes) || p->dwServiceType != SERVICE_WIN32_OWN_PROCESS ||
        !p->lpBinaryPathName || !p->lpServiceStartName || _wcsicmp(p->lpServiceStartName, L"LocalSystem") != 0)
        return ServiceImage::Unknown;
    if (command)
        *command = p->lpBinaryPathName;
    return classifyService(p->lpBinaryPathName);
}
inline SERVICE_STATUS_PROCESS status(SC_HANDLE svc) {
    SERVICE_STATUS_PROCESS info{};
    DWORD len = 0;
    require(QueryServiceStatusEx(svc, SC_STATUS_PROCESS_INFO, reinterpret_cast<LPBYTE>(&info), sizeof(info),
                                 &len) != FALSE,
            "无法读取 MaoLink 服务状态");
    return info;
}
inline string hex(const unsigned char* data, size_t length) {
    constexpr char chars[] = "0123456789abcdef";
    string result;
    for (size_t i = 0; i < length; ++i) {
        result.push_back(chars[data[i] >> 4]);
        result.push_back(chars[data[i] & 15]);
    }
    return result;
}
inline string nonce() {
    BYTE buf[32]{};
    require(BCryptGenRandom(nullptr, buf, sizeof buf, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0);
    return hex(buf, sizeof buf);
}
inline bool digestText(std::string_view text) {
    return text.size() == 64 && text.find_first_not_of("0123456789abcdef") == string::npos;
}
inline string ascii(std::wstring_view value) {
    string result;
    result.reserve(value.size());
    for (const auto c : value) {
        require(c >= 0x20 && c < 0x7f);
        result.push_back(static_cast<char>(c));
    }
    return result;
}

// No reopening by name between hashing and copying. Hold this object through CreateProcess/ShellExecute.
struct Verified {
    Handle file;
    string digest;
    explicit Verified(const fs::path& path, std::string_view expected = {}) {
        file.reset(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
        BY_HANDLE_FILE_INFORMATION info{};
        require(file.get() != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file.get(), &info) &&
                    !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) &&
                    !info.nFileSizeHigh && info.nFileSizeLow && info.nFileSizeLow <= 256 * 1024 * 1024,
                "服务所需文件缺失或不可用，请完整解压安装包");
        BCRYPT_HASH_HANDLE h = nullptr;
        require(BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &h, nullptr, 0, nullptr, 0, 0) == 0);
        std::unique_ptr<std::remove_pointer_t<BCRYPT_HASH_HANDLE>, decltype(&BCryptDestroyHash)> hash(
            h, BCryptDestroyHash);
        std::array<BYTE, 65536> buf{};
        DWORD n = 0;
        for (;;) {
            require(ReadFile(file.get(), buf.data(), DWORD(buf.size()), &n, nullptr) != FALSE);
            if (!n)
                break;
            require(BCryptHashData(h, buf.data(), n, 0) == 0);
        }
        BYTE result[32]{};
        require(BCryptFinishHash(h, result, sizeof result, 0) == 0);
        digest = hex(result, sizeof result);
        require(expected.empty() || digest == expected, "服务文件与当前版本不匹配，请重新解压完整安装包");
    }
    void copyTo(const fs::path& dest) const {
        Handle out(
            CreateFileW(dest.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
        require(out.get() != INVALID_HANDLE_VALUE && SetFilePointerEx(file.get(), {}, nullptr, FILE_BEGIN));
        std::array<BYTE, 65536> buf{};
        for (;;) {
            DWORD n = 0, written = 0;
            require(ReadFile(file.get(), buf.data(), DWORD(buf.size()), &n, nullptr) != FALSE);
            if (!n)
                break;
            require(WriteFile(out.get(), buf.data(), n, &written, nullptr) && written == n);
        }
        require(FlushFileBuffers(out.get()) != FALSE);
        out.reset();
        Verified check(dest, digest);
    }
};

// Always finish or cancel the overlapped operation before the stack buffer is destroyed.
struct Operation {
    Handle event{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OVERLAPPED ov{};
    Operation() {
        require(bool(event));
        ov.hEvent = event.get();
    }
    DWORD complete(HANDLE pipe, BOOL done, DWORD waitMs, HANDLE cancel = nullptr) {
        DWORD bytes = 0;
        if (!done) {
            require(GetLastError() == ERROR_IO_PENDING);
            HANDLE signals[] = {event.get(), cancel};
            if (WaitForMultipleObjects(cancel ? 2 : 1, signals, FALSE, waitMs) != WAIT_OBJECT_0) {
                CancelIoEx(pipe, &ov);
                GetOverlappedResult(pipe, &ov, &bytes, TRUE);
                throw std::runtime_error("服务通信已停止或超时，请检查服务状态");
            }
        }
        require(GetOverlappedResult(pipe, &ov, &bytes, FALSE) != FALSE);
        return bytes;
    }
};
inline void transfer(HANDLE pipe, bool writing, void* data, DWORD size, ULONGLONG until, HANDLE cancel = nullptr) {
    auto p = static_cast<BYTE*>(data);
    while (size) {
        auto now = GetTickCount64();
        require(now < until);
        Operation op;
        const BOOL ok =
            writing ? WriteFile(pipe, p, size, nullptr, &op.ov) : ReadFile(pipe, p, size, nullptr, &op.ov);
        const auto count = op.complete(pipe, ok, DWORD(until - now), cancel);
        require(count && count <= size);
        p += count;
        size -= count;
    }
}
inline void send(HANDLE pipe, std::string_view text, DWORD ms = 6000, HANDLE cancel = nullptr) {
    require(!text.empty() && text.size() <= maxBytes);
    DWORD count = DWORD(text.size());
    const auto until = GetTickCount64() + ms;
    transfer(pipe, true, &count, sizeof count, until, cancel);
    transfer(pipe, true, const_cast<char*>(text.data()), count, until, cancel);
}
inline string receive(HANDLE pipe, DWORD ms = 6000, DWORD limit = maxBytes, HANDLE cancel = nullptr) {
    const auto until = GetTickCount64() + ms;
    DWORD count = 0;
    transfer(pipe, false, &count, sizeof count, until, cancel);
    require(count && count <= limit);
    string result(count, '\0');
    transfer(pipe, false, result.data(), count, until, cancel);
    return result;
}
} // namespace ml::serviceMode::wire
