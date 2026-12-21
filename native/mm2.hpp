#pragma once
#include <cstdint>
#include <string>

// In-process decryptor for the protected "mm2.<salt>.<nonce>.<ciphertext>" profile
// returned by the account profile API (5.6.3). Mirrors native-export/tools/mm2_decrypt.py
// without requiring Python at runtime and without reading any other client's local store.
namespace mm2 {
bool isProtected(const std::string& profile);

struct Decoded {
    std::string body;      // standard Clash YAML (or JSON) carried by the envelope
    std::int64_t gen = 0;  // inner envelope generation, 0 when absent
};

// Decrypts with the current account session token. Throws std::runtime_error.
Decoded decode(const std::string& profile, const std::string& token);
} // namespace mm2
