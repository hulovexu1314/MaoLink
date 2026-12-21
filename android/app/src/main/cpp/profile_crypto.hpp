#pragma once

#include <jni.h>
#include <array>
#include <cstddef>
#include <string>
#include <vector>

// Android bindings for the desktop account client's platform primitives.
// Envelope handling and validation stay in the shared implementation.
namespace ml::mobile {
void initProfileCrypto(JavaVM* vm);
void clearBytes(void* data, size_t size) noexcept;
std::array<unsigned char, 32> hmacSha256(const unsigned char* key, size_t keySize,
                                         const unsigned char* data, size_t dataSize);
std::vector<unsigned char> aesGcmOpen(const std::array<unsigned char, 32>& key,
                                      const std::vector<unsigned char>& nonce,
                                      const std::vector<unsigned char>& sealed,
                                      const std::string& aad);
} // namespace ml::mobile
