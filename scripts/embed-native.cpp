// Build-time tool: embed-native.exe <stageDir> <outDir> [--lite]
// Only the independent executables, routing databases and notices are packaged.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <bcrypt.h>
#include <compressapi.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
namespace fs = std::filesystem;
using Bytes = std::vector<BYTE>;

void require(bool ok, const char* reason) {
    if (!ok)
        throw std::runtime_error(reason);
}

void checkPath(const fs::path& path, bool directory) {
    const DWORD attributes = GetFileAttributesW(path.c_str());
    require(attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
                bool(attributes & FILE_ATTRIBUTE_DIRECTORY) == directory,
            "Missing or redirected input path");
}

Bytes read(const fs::path& path) {
    checkPath(path, false);
    const auto size = fs::file_size(path);
    require(size && size <= 256u * 1024 * 1024, "Unexpected input size");
    Bytes data(static_cast<size_t>(size));
    std::ifstream file(path, std::ios::binary);
    require(file.read(reinterpret_cast<char*>(data.data()), size).good() && file.peek() == EOF,
            "Input read failed");
    return data;
}

void write(const fs::path& path, std::string_view data) {
    if (fs::exists(path))
        checkPath(path, false);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(data.data(), data.size());
    file.close();
    require(file.good(), "Output write failed");
}

std::string sha256(Bytes& data) {
    std::array<BYTE, 32> hash{};
    require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, data.data(), ULONG(data.size()), hash.data(),
                       ULONG(hash.size())) == 0,
            "Cannot compute SHA-256");
    std::string value;
    constexpr char digits[] = "0123456789abcdef";
    for (auto b : hash) {
        value += digits[b >> 4];
        value += digits[b & 15];
    }
    return value;
}

Bytes compress(const Bytes& data) {
    COMPRESSOR_HANDLE handle{};
    require(CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &handle), "Cannot create LZMS compressor");
    std::unique_ptr<std::remove_pointer_t<COMPRESSOR_HANDLE>, decltype(&CloseCompressor)> owner(
        handle, CloseCompressor);
    const DWORD block = 64 * 1024 * 1024;
    require(SetCompressorInformation(handle, COMPRESS_INFORMATION_CLASS_BLOCK_SIZE, &block, sizeof(block)),
            "Cannot configure LZMS block size");
    SIZE_T size{};
    require(!Compress(handle, data.data(), data.size(), nullptr, 0, &size) &&
                GetLastError() == ERROR_INSUFFICIENT_BUFFER && size,
            "Cannot size compressed data");
    Bytes packed(size);
    require(Compress(handle, data.data(), data.size(), packed.data(), packed.size(), &size) && size,
            "LZMS compression failed");
    packed.resize(size);
    return packed;
}

void verify(const Bytes& packed, const Bytes& data) {
    DECOMPRESSOR_HANDLE handle{};
    require(CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &handle), "Cannot create LZMS decoder");
    std::unique_ptr<std::remove_pointer_t<DECOMPRESSOR_HANDLE>, decltype(&CloseDecompressor)> owner(
        handle, CloseDecompressor);
    Bytes copy(data.size());
    SIZE_T size{};
    require(Decompress(handle, packed.data(), packed.size(), copy.data(), copy.size(), &size) &&
                size == data.size() && copy == data,
            "LZMS verification failed");
}

std::vector<std::string> inputs(const fs::path& stage, bool lite) {
    checkPath(stage, true);
    checkPath(stage / "core", true);
    checkPath(stage / "licenses", true);
    std::vector<std::string> files{"MaoLinkService.exe", "core/mihomo-windows-amd64-compatible-v1.19.35.exe",
                                   "core/Country.mmdb", "core/geosite.dat"};
    if (!lite)
        files.emplace_back("core/sing-box.exe");
    const auto before = files.size();
    for (const auto& entry : fs::directory_iterator(stage / "licenses")) {
        checkPath(entry.path(), false);
        const auto name = entry.path().filename().string();
        constexpr auto valid = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_.-";
        require(!name.empty() && name.front() != '.' && name.back() != '.' &&
                    name.find_first_not_of(valid) == std::string::npos,
                "Invalid license filename");
        files.emplace_back("licenses/" + name);
    }
    require(files.size() > before && files.size() < 1000, "Missing or unexpected number of license files");
    std::sort(files.begin(), files.end());
    return files;
}

void build(const fs::path& stage, const fs::path& out, bool lite) {
    const auto files = inputs(stage, lite);
    fs::create_directories(out);
    checkPath(out, true);
    std::ostringstream header, rc;
    header << "#pragma once\nnamespace standalone::bundle {\n"
              "struct File { const char* path; unsigned id, size, packed; const char* sha256; };\n"
              "inline constexpr File files[] = {\n";
    rc << "#pragma code_page(65001)\r\n";
    size_t rawBytes = 0, packedBytes = 0;
    unsigned id = 1000;
    for (const auto& name : files) {
        std::cout << name << ": " << std::flush;
        auto data = read(stage / name);
        const auto packed = compress(data);
        verify(packed, data);
        const auto dest = out / ("standalone-" + std::to_string(++id) + ".bin");
        write(dest, {reinterpret_cast<const char*>(packed.data()), packed.size()});
        header << "    {\"" << name << "\", " << id << ", " << data.size() << ", " << packed.size()
               << ", \"" << sha256(data) << "\"},\n";
        auto path = dest.generic_u8string();
        rc << id << " RCDATA \"" << reinterpret_cast<const char*>(path.c_str()) << "\"\r\n";
        rawBytes += data.size();
        packedBytes += packed.size();
        std::cout << data.size() << " -> " << packed.size() << " bytes\n";
    }
    header << "};\n}\n";
    write(out / "standalone_data.hpp", header.str());
    write(out / "standalone.rc", rc.str());
    std::cout << "Total " << rawBytes << " -> " << packedBytes << " bytes\n";
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if ((argc != 3 && argc != 4) || (argc == 4 && std::wstring_view(argv[3]) != L"--lite")) {
        std::cerr << "Usage: embed-native.exe <stageDir> <outDir> [--lite]\n";
        return 2;
    }
    try {
        build(fs::absolute(argv[1]), fs::absolute(argv[2]), argc == 4);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Cannot embed native resources: " << e.what() << '\n';
        return 1;
    }
}
