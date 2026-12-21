#include "profile_crypto.hpp"
#include <QMessageAuthenticationCode>
#include <stdexcept>

namespace ml::mobile {
namespace {
JavaVM* jvm = nullptr;

[[noreturn]] void failed() {
    throw std::runtime_error("账号配置验证失败，请重新同步或登录");
}

struct SensitiveArray {
    JNIEnv* env;
    jbyteArray value;
    ~SensitiveArray() {
        if (!value) return;
        const jbyte zeros[32]{};
        if (!env->ExceptionCheck()) env->SetByteArrayRegion(value, 0, 32, zeros);
    }
};
} // namespace

void initProfileCrypto(JavaVM* vm) { jvm = vm; }

void clearBytes(void* data, size_t size) noexcept {
    // Android's memset_explicit requires API 34. Cover our full API range.
    auto* p = static_cast<volatile unsigned char*>(data);
    while (size--) *p++ = 0;
}

std::array<unsigned char, 32> hmacSha256(const unsigned char* key, size_t keySize,
                                         const unsigned char* data, size_t dataSize) {
    std::array<unsigned char, 32> result{};
    const auto written = QMessageAuthenticationCode::hashInto(
        QSpan<unsigned char>(result), QByteArrayView(data, qsizetype(dataSize)),
        QByteArrayView(key, qsizetype(keySize)), QCryptographicHash::Sha256);
    if (written.size() != qsizetype(result.size())) {
        clearBytes(result.data(), result.size());
        failed();
    }
    return result;
}

std::vector<unsigned char> aesGcmOpen(const std::array<unsigned char, 32>& key,
                                      const std::vector<unsigned char>& nonce,
                                      const std::vector<unsigned char>& sealed,
                                      const std::string& aad) {
    JNIEnv* env = nullptr;
    constexpr size_t tagBytes = 16;
    if (!jvm || jvm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK ||
        nonce.size() != 12 || sealed.size() <= tagBytes || sealed.size() > 6 * 1024 * 1024)
        failed();
    auto type = env->FindClass("io/maolink/app/Native");
    if (!type) failed();
    auto verify = env->GetStaticMethodID(type, "openAuthenticated",
                                        "([B[B[BLjava/nio/ByteBuffer;Ljava/nio/ByteBuffer;)I");
    if (!verify) failed();
    auto copy = [&](const void* data, size_t size) {
        auto array = env->NewByteArray(jsize(size));
        if (!array) failed();
        env->SetByteArrayRegion(array, 0, jsize(size), static_cast<const jbyte*>(data));
        if (env->ExceptionCheck()) failed();
        return array;
    };
    std::vector<unsigned char> plain(sealed.size() - tagBytes);
    auto input = env->NewDirectByteBuffer(const_cast<unsigned char*>(sealed.data()), jlong(sealed.size()));
    if (!input) failed();
    auto output = env->NewDirectByteBuffer(plain.data(), jlong(plain.size()));
    if (!output) failed();
    auto iv = copy(nonce.data(), nonce.size());
    auto header = copy(aad.data(), aad.size());
    SensitiveArray secret{env, copy(key.data(), key.size())};
    const auto length = env->CallStaticIntMethod(type, verify, secret.value, iv, header, input, output);
    if (env->ExceptionCheck() || length != jint(plain.size())) {
        clearBytes(plain.data(), plain.size());
        failed();
    }
    return plain;
}
} // namespace ml::mobile
