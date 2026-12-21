#pragma once
#include <windows.h>
#include <sddl.h>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

namespace ml {
// Concord's standalone CLI accepts only a file. The directory is either a fresh
// random per-run directory or the protected service directory. Do not overwrite
// any existing file or follow a reparse point. The handle is never inherited.
// Windows deletes the profile on the last close, even if MaoLink crashes.
class ConcordProfile final {
    struct Close {
        void operator()(HANDLE h) const noexcept {
            if (h != INVALID_HANDLE_VALUE)
                CloseHandle(h);
        }
    };
    std::unique_ptr<void, Close> handle;

  public:
    void create(const std::filesystem::path& home, const std::string& config) {
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                L"D:P(A;;FA;;;SY)(A;;FA;;;OW)", SDDL_REVISION_1, &descriptor, nullptr))
            throw std::runtime_error("无法保护 Concord 临时配置");
        std::unique_ptr<void, decltype(&LocalFree)> owner(descriptor, LocalFree);
        SECURITY_ATTRIBUTES attrs{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
        handle.reset(CreateFileW((home / L"config.yaml").c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                                 &attrs, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE |
                                                         FILE_FLAG_OPEN_REPARSE_POINT,
                                 nullptr));
        DWORD written = 0;
        if (handle.get() == INVALID_HANDLE_VALUE || config.size() > MAXDWORD ||
            !WriteFile(handle.get(), config.data(), static_cast<DWORD>(config.size()), &written, nullptr) ||
            written != config.size())
            throw std::runtime_error("无法创建 Concord 临时配置，请检查运行目录权限");
    }
    void close() noexcept { handle.reset(); }
};
} // namespace ml
