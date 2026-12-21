// mm2 profile decryption, ported from native-export/tools/mm2_decrypt.py.
//
//   profile  = "mm2." + b64url(salt[16]) + "." + b64url(nonce[12]) + "." + b64url(ct || tag[16])
//   ikm      = HMAC-SHA256(PROFILE_SECRET, token)
//   key      = HKDF-SHA256(ikm, salt, info="maomao/profile/v2", 32)
//   plain    = AES-256-GCM(key, nonce, aad=profile up to last '.', ct || tag)
//   payload  = raw DEFLATE (RFC 1951, windowBits=-15) -> JSON {v, fmt, gen, exp, body}
//
// Only the body is returned to the caller. Keys, plaintext and compressed buffers are
// wiped before returning or throwing. No input, token or key is written to a log.
#include "mm2.hpp"
#include "export.hpp"
#if defined(__ANDROID__)
#include "profile_crypto.hpp"
#else
#include <bcrypt.h>
#endif
#include <algorithm>
#include <array>
#include <cstring>
#include <string_view>
#include <vector>

namespace mm2 {
namespace {
using Bytes = std::vector<unsigned char>;

constexpr std::array<unsigned char, 32> kProfileSecret = {
    0x55, 0xdd, 0xf6, 0xb6, 0x6d, 0x30, 0x62, 0xe5, 0x7a, 0xad, 0xfa, 0xb9, 0x8f, 0xdb, 0xdb, 0xfe,
    0x7a, 0x56, 0x95, 0x16, 0xee, 0x3a, 0x92, 0xb6, 0x5b, 0x78, 0xee, 0xdc, 0x6f, 0xd7, 0xf0, 0x8f};
constexpr char kHkdfInfo[] = "maomao/profile/v2";
constexpr size_t kMaxProfile = 6 * 1024 * 1024;   // base64 text of the whole envelope
constexpr size_t kMaxInflated = 24 * 1024 * 1024; // deflate output (envelope + body)
constexpr size_t kMaxBody = 12 * 1024 * 1024;     // matches mx::maxBytes in account_parser.cpp

[[noreturn]] void corrupt() {
    throw std::runtime_error("mm2 配置无效或已损坏。");
}

void wipe(void* data, size_t size) {
    if (data && size)
#if defined(__ANDROID__)
        ml::mobile::clearBytes(data, size);
#else
        SecureZeroMemory(data, size);
#endif
}

template <size_t N> void wipe(std::array<unsigned char, N>& buffer) {
    wipe(buffer.data(), buffer.size());
}

std::string trim(const std::string& s) {
    const auto a = s.find_first_not_of(" \t\r\n");
    return a == std::string::npos ? std::string{} : s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

// RFC 4648 base64url without requiring padding; '=' is accepted only as trailing padding.
Bytes decodeBase64Url(std::string_view text, size_t maxBytes) {
    size_t len = text.size();
    while (len > 0 && text[len - 1] == '=')
        --len;
    if (len == 0 || len % 4 == 1 || (text.size() - len) > 2)
        corrupt();
    const size_t maxChars = (maxBytes + 2) / 3 * 4;
    if (len > maxChars || text.size() > maxChars)
        corrupt();
    Bytes out;
    out.reserve(len / 4 * 3 + 3);
    unsigned buffer = 0;
    int bits = 0;
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        unsigned value;
        if (c >= 'A' && c <= 'Z')
            value = c - 'A';
        else if (c >= 'a' && c <= 'z')
            value = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            value = c - '0' + 52;
        else if (c == '-')
            value = 62;
        else if (c == '_')
            value = 63;
        else
            corrupt();
        buffer = (buffer << 6) | value;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<unsigned char>((buffer >> bits) & 0xFF));
        }
    }
    if (bits > 0 && (buffer & ((1u << bits) - 1u)) != 0)
        corrupt(); // non-canonical trailing bits
    if (out.size() > maxBytes)
        corrupt();
    return out;
}

#if defined(__ANDROID__)
using ml::mobile::aesGcmOpen;
using ml::mobile::hmacSha256;
#else
struct HashState {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~HashState() {
        if (hash)
            BCryptDestroyHash(hash);
        if (alg)
            BCryptCloseAlgorithmProvider(alg, 0);
    }
};

// HMAC-SHA256 with an arbitrary key length (BCrypt requires the key at CreateHash time).
std::array<unsigned char, 32> hmacSha256(const unsigned char* key, size_t keySize, const unsigned char* data,
                                         size_t dataSize) {
    HashState state;
    std::array<unsigned char, 32> out{};
    NTSTATUS status = BCryptOpenAlgorithmProvider(&state.alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                                  BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (status == 0)
        status = BCryptCreateHash(state.alg, &state.hash, nullptr, 0, const_cast<PUCHAR>(key),
                                  static_cast<ULONG>(keySize), 0);
    if (status == 0)
        status = BCryptHashData(state.hash, const_cast<PUCHAR>(data), static_cast<ULONG>(dataSize), 0);
    if (status == 0)
        status = BCryptFinishHash(state.hash, out.data(), static_cast<ULONG>(out.size()), 0);
    if (status != 0) {
        wipe(out);
        throw std::runtime_error("mm2 配置解密失败。");
    }
    return out;
}

// AES-256-GCM open. ctAndTag is ciphertext followed by the 16-byte authentication tag.
Bytes aesGcmOpen(const std::array<unsigned char, 32>& key, const Bytes& nonce, const Bytes& ctAndTag,
                 const std::string& aad) {
    if (ctAndTag.size() < 16 || ctAndTag.size() > kMaxProfile)
        corrupt();
    const size_t cipherSize = ctAndTag.size() - 16;
    Bytes plain(cipherSize);
    NTSTATUS status = 0;
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE handle = nullptr;
    struct Cleanup {
        BCRYPT_ALG_HANDLE& alg;
        BCRYPT_KEY_HANDLE& handle;
        ~Cleanup() {
            if (handle)
                BCryptDestroyKey(handle);
            if (alg)
                BCryptCloseAlgorithmProvider(alg, 0);
        }
    } cleanup{alg, handle};
    status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0);
    if (status == 0)
        status = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, const_cast<PUCHAR>(reinterpret_cast<const BYTE*>(BCRYPT_CHAIN_MODE_GCM)),
                                   static_cast<ULONG>(sizeof(BCRYPT_CHAIN_MODE_GCM)), 0);
    if (status == 0)
        status = BCryptGenerateSymmetricKey(alg, &handle, nullptr, 0, const_cast<PUCHAR>(key.data()),
                                            static_cast<ULONG>(key.size()), 0);
    ULONG written = 0;
    if (status == 0) {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;
        BCRYPT_INIT_AUTH_MODE_INFO(auth);
        auth.pbNonce = const_cast<PUCHAR>(nonce.data());
        auth.cbNonce = static_cast<ULONG>(nonce.size());
        auth.pbAuthData = const_cast<PUCHAR>(reinterpret_cast<const BYTE*>(aad.data()));
        auth.cbAuthData = static_cast<ULONG>(aad.size());
        auth.pbTag = const_cast<PUCHAR>(ctAndTag.data() + cipherSize);
        auth.cbTag = 16;
        status = BCryptDecrypt(handle, const_cast<PUCHAR>(ctAndTag.data()), static_cast<ULONG>(cipherSize), &auth,
                               nullptr, 0, cipherSize ? plain.data() : nullptr, static_cast<ULONG>(plain.size()),
                               &written, 0);
    }
    if (status != 0 || written != cipherSize) {
        wipe(plain.data(), plain.size());
        throw std::runtime_error("mm2 配置解密失败。");
    }
    return plain;
}
#endif

// Minimal raw DEFLATE (RFC 1951) decoder: stored, fixed and dynamic blocks.
class Inflater {
  public:
    Inflater(const unsigned char* data, size_t size, size_t limit) : in_(data), inSize_(size), limit_(limit) {
        out_.reserve(std::min<size_t>(limit_, size * 4 + 1024));
    }
    std::string run() {
        bool final = false;
        while (!final) {
            final = bits(1) != 0;
            const unsigned type = bits(2);
            if (type == 0)
                stored();
            else if (type == 1) {
                fixed();
                codes();
            } else if (type == 2) {
                dynamic();
                codes();
            } else {
                corrupt();
            }
        }
        return std::move(out_);
    }

  private:
    struct Huffman {
        unsigned short count[16]{};
        unsigned short symbol[288]{};
    };
    const unsigned char* in_;
    size_t inSize_;
    size_t pos_ = 0;
    size_t limit_;
    unsigned bitBuf_ = 0;
    int bitCount_ = 0;
    std::string out_;

    unsigned bits(int need) {
        if (need == 0)
            return 0;
        while (bitCount_ < need) {
            if (pos_ >= inSize_)
                corrupt();
            bitBuf_ |= static_cast<unsigned>(in_[pos_++]) << bitCount_;
            bitCount_ += 8;
        }
        const unsigned value = bitBuf_ & ((1u << need) - 1u);
        bitBuf_ >>= need;
        bitCount_ -= need;
        return value;
    }

    void stored() {
        bitBuf_ = 0;
        bitCount_ = 0;
        if (pos_ + 4 > inSize_)
            corrupt();
        const size_t len = static_cast<size_t>(in_[pos_]) | (static_cast<size_t>(in_[pos_ + 1]) << 8);
        const size_t nlen = static_cast<size_t>(in_[pos_ + 2]) | (static_cast<size_t>(in_[pos_ + 3]) << 8);
        pos_ += 4;
        if ((len ^ 0xFFFFu) != nlen || pos_ + len > inSize_ || out_.size() + len > limit_)
            corrupt();
        out_.append(reinterpret_cast<const char*>(in_ + pos_), len);
        pos_ += len;
    }

    // Returns 0 for a complete code, > 0 for an incomplete one, and throws when over-subscribed.
    static int build(Huffman& h, const unsigned char* lengths, int n) {
        std::memset(h.count, 0, sizeof h.count);
        for (int i = 0; i < n; ++i) {
            if (lengths[i] > 15)
                corrupt();
            ++h.count[lengths[i]];
        }
        h.count[0] = 0;
        int left = 1;
        for (int len = 1; len <= 15; ++len) {
            left <<= 1;
            left -= h.count[len];
            if (left < 0)
                corrupt();
        }
        unsigned short offsets[16]{};
        for (int len = 1; len < 15; ++len)
            offsets[len + 1] = static_cast<unsigned short>(offsets[len] + h.count[len]);
        for (int symbol = 0; symbol < n; ++symbol)
            if (lengths[symbol])
                h.symbol[offsets[lengths[symbol]]++] = static_cast<unsigned short>(symbol);
        return left;
    }

    int decode(const Huffman& h) {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            code |= static_cast<int>(bits(1));
            const int count = h.count[len];
            const int offset = code - first;
            if (offset < count) {
                if (offset < 0)
                    corrupt();
                return h.symbol[index + offset];
            }
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        corrupt();
    }

    void codes() {
        static constexpr unsigned short kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13, 15, 17, 19, 23, 27,
                                                        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr unsigned char kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                                        2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr unsigned short kDistBase[30] = {1,    2,    3,    4,    5,    7,     9,     13,    17,    25,
                                                         33,   49,   65,   97,   129,  193,   257,   385,   513,   769,
                                                         1025, 1537, 2049, 3073, 4097, 6145,  8193,  12289, 16385, 24577};
        static constexpr unsigned char kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2,  2,  3,  3,  4,  4,  5,  5,  6,
                                                         6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            const int symbol = decode(lengthCode_);
            if (symbol < 256) {
                if (out_.size() >= limit_)
                    corrupt();
                out_.push_back(static_cast<char>(symbol));
                continue;
            }
            if (symbol == 256)
                return;
            const int lengthIndex = symbol - 257;
            if (lengthIndex < 0 || lengthIndex >= 29)
                corrupt();
            const size_t length = kLenBase[lengthIndex] + bits(kLenExtra[lengthIndex]);
            const int distSymbol = decode(distCode_);
            if (distSymbol < 0 || distSymbol >= 30)
                corrupt();
            const size_t dist = kDistBase[distSymbol] + bits(kDistExtra[distSymbol]);
            if (dist == 0 || dist > out_.size() || out_.size() + length > limit_)
                corrupt();
            for (size_t i = 0; i < length; ++i) {
                const char c = out_[out_.size() - dist];
                out_.push_back(c);
            }
        }
    }

    void fixed() {
        unsigned char lengths[288];
        for (int i = 0; i <= 143; ++i)
            lengths[i] = 8;
        for (int i = 144; i <= 255; ++i)
            lengths[i] = 9;
        for (int i = 256; i <= 279; ++i)
            lengths[i] = 7;
        for (int i = 280; i <= 287; ++i)
            lengths[i] = 8;
        if (build(lengthCode_, lengths, 288) != 0)
            corrupt();
        unsigned char dist[32];
        for (int i = 0; i < 32; ++i)
            dist[i] = 5;
        if (build(distCode_, dist, 32) != 0)
            corrupt();
    }

    void dynamic() {
        static constexpr unsigned char kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nlen = static_cast<int>(bits(5)) + 257;
        const int ndist = static_cast<int>(bits(5)) + 1;
        const int ncode = static_cast<int>(bits(4)) + 4;
        if (nlen > 286 || ndist > 30)
            corrupt();
        unsigned char lengths[320]{};
        for (int i = 0; i < ncode; ++i)
            lengths[kOrder[i]] = static_cast<unsigned char>(bits(3));
        Huffman codeLengthCode;
        if (build(codeLengthCode, lengths, 19) != 0)
            corrupt();
        const int total = nlen + ndist;
        int index = 0;
        while (index < total) {
            const int symbol = decode(codeLengthCode);
            if (symbol < 16) {
                lengths[index++] = static_cast<unsigned char>(symbol);
                continue;
            }
            unsigned char value = 0;
            int repeat;
            if (symbol == 16) {
                if (index == 0)
                    corrupt();
                value = lengths[index - 1];
                repeat = 3 + static_cast<int>(bits(2));
            } else if (symbol == 17) {
                repeat = 3 + static_cast<int>(bits(3));
            } else if (symbol == 18) {
                repeat = 11 + static_cast<int>(bits(7));
            } else {
                corrupt();
            }
            if (index + repeat > total)
                corrupt();
            while (repeat-- > 0)
                lengths[index++] = value;
        }
        if (lengths[256] == 0)
            corrupt();
        int err = build(lengthCode_, lengths, nlen);
        if (err < 0 || (err > 0 && nlen != lengthCode_.count[0] + lengthCode_.count[1]))
            corrupt();
        err = build(distCode_, lengths + nlen, ndist);
        if (err < 0 || (err > 0 && ndist != distCode_.count[0] + distCode_.count[1]))
            corrupt();
    }

    Huffman lengthCode_;
    Huffman distCode_;
};
} // namespace

bool isProtected(const std::string& profile) {
    return trim(profile).starts_with("mm2.");
}

Decoded decode(const std::string& profile, const std::string& token) {
    if (token.empty())
        throw std::runtime_error("当前会话没有可用的解密令牌，请重新登录。");
    const std::string text = trim(profile);
    if (text.size() > kMaxProfile)
        throw std::runtime_error("mm2 配置超过大小上限。");
    std::string_view view(text);
    std::string_view part[4];
    size_t start = 0;
    int count = 0;
    for (;;) {
        const size_t dot = view.find('.', start);
        if (count >= 4)
            corrupt();
        if (dot == std::string_view::npos) {
            part[count++] = view.substr(start);
            break;
        }
        part[count++] = view.substr(start, dot - start);
        start = dot + 1;
    }
    if (count != 4 || part[0] != "mm2")
        corrupt();
    Bytes salt = decodeBase64Url(part[1], 16);
    Bytes nonce = decodeBase64Url(part[2], 12);
    Bytes sealed = decodeBase64Url(part[3], kMaxProfile);
    if (salt.size() != 16 || nonce.size() != 12 || sealed.size() < 16 || sealed.size() > kMaxProfile)
        corrupt();
    // AAD is the mm2 string up to (not including) the last '.', built from the validated parts.
    const std::string aad = text.substr(0, text.size() - part[3].size() - 1);

    std::array<unsigned char, 32> key{};
    std::array<unsigned char, 32> pseudoRandom{};
    std::array<unsigned char, 32> hkdfBlock{};
    std::array<unsigned char, 32> ikm{};
    struct KeyWipe {
        std::array<unsigned char, 32>&a, &b, &c, &d;
        ~KeyWipe() {
            wipe(a);
            wipe(b);
            wipe(c);
            wipe(d);
        }
    } keyWipe{key, pseudoRandom, hkdfBlock, ikm};

    ikm = hmacSha256(kProfileSecret.data(), kProfileSecret.size(), reinterpret_cast<const unsigned char*>(token.data()),
                     token.size());
    pseudoRandom = hmacSha256(salt.data(), salt.size(), ikm.data(), ikm.size());
    std::memcpy(hkdfBlock.data(), kHkdfInfo, sizeof(kHkdfInfo) - 1);
    hkdfBlock[sizeof(kHkdfInfo) - 1] = 0x01;
    // T(1) = HMAC-SHA256(PRK, info || 0x01); only the first 18 bytes belong to the message.
    key = hmacSha256(pseudoRandom.data(), pseudoRandom.size(), hkdfBlock.data(), sizeof(kHkdfInfo));

    Bytes plain = aesGcmOpen(key, nonce, sealed, aad);
    struct BufferWipe {
        Bytes& buffer;
        ~BufferWipe() { wipe(buffer.data(), buffer.size()); }
    } plainWipe{plain};
    std::string inflated = Inflater(plain.data(), plain.size(), kMaxInflated).run();
    struct InflatedWipe {
        std::string& text;
        ~InflatedWipe() { wipe(text.data(), text.size()); }
    } inflatedWipe{inflated};

    Decoded result;
    if (!inflated.empty() && inflated.front() == '{') {
        auto envelope = mx::Json::parse(inflated, nullptr, false);
        if (envelope.is_discarded() || !envelope.is_object())
            throw std::runtime_error("mm2 配置内容无效。");
        const auto body = envelope.find("body");
        if (body == envelope.end() || !body->is_string())
            throw std::runtime_error("mm2 配置内容无效。");
        result.body = body->get<std::string>();
        const auto gen = envelope.find("gen");
        if (gen != envelope.end() && gen->is_number_integer()) {
            const auto value = gen->get<std::int64_t>();
            if (value > 0)
                result.gen = value;
        }
    } else {
        result.body = std::move(inflated);
    }
    if (result.body.empty())
        throw std::runtime_error("mm2 配置内容为空。");
    if (result.body.size() > kMaxBody)
        throw std::runtime_error("mm2 配置超过 12 MB 上限。");
    return result;
}
} // namespace mm2
