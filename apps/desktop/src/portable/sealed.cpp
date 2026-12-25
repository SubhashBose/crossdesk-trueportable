#include "portable/sealed.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <memory>

namespace crossdesk::portable {
namespace {
constexpr size_t kNonceSize = 12, kTagSize = 16;

unsigned char* Bytes(std::string& text) {
  return reinterpret_cast<unsigned char*>(text.data());
}
const unsigned char* Bytes(const std::string& text) {
  return reinterpret_cast<const unsigned char*>(text.data());
}

struct Wiped {
  std::string text;
  explicit Wiped(size_t size) : text(size, '\0') {}
  ~Wiped() { OPENSSL_cleanse(text.data(), text.size()); }
};

using Cipher = std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)>;
}  // namespace

std::optional<std::string> Seal(const std::string& key, const std::string& label,
                                const std::string& value) {
  Cipher cipher(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
  std::string out(kNonceSize + value.size() + kTagSize, '\0');
  int size = 0;
  if (!cipher || RAND_bytes(Bytes(out), kNonceSize) != 1 ||
      EVP_EncryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr, Bytes(key), Bytes(out)) != 1 ||
      EVP_EncryptUpdate(cipher.get(), nullptr, &size, Bytes(label),
                        static_cast<int>(label.size())) != 1 ||
      EVP_EncryptUpdate(cipher.get(), Bytes(out) + kNonceSize, &size, Bytes(value),
                        static_cast<int>(value.size())) != 1 ||
      EVP_EncryptFinal_ex(cipher.get(), Bytes(out) + kNonceSize + size, &size) != 1 ||
      EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_GET_TAG, kTagSize,
                          Bytes(out) + kNonceSize + value.size()) != 1)
    return std::nullopt;
  return out;
}

bool Open(const std::string& key, const std::string& label, const std::string& sealed,
          std::string& value) {
  if (sealed.size() < kNonceSize + kTagSize) return false;
  const size_t length = sealed.size() - kNonceSize - kTagSize;
  Cipher cipher(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
  Wiped plain(length);
  std::string tag = sealed.substr(kNonceSize + length);
  int size = 0;
  // OpenSSL needs a valid output pointer even when nothing is left to write.
  unsigned char rest[16];
  if (!cipher ||
      EVP_DecryptInit_ex(cipher.get(), EVP_aes_256_gcm(), nullptr, Bytes(key), Bytes(sealed)) != 1 ||
      EVP_DecryptUpdate(cipher.get(), nullptr, &size, Bytes(label),
                        static_cast<int>(label.size())) != 1 ||
      EVP_DecryptUpdate(cipher.get(), Bytes(plain.text), &size, Bytes(sealed) + kNonceSize,
                        static_cast<int>(length)) != 1 ||
      EVP_CIPHER_CTX_ctrl(cipher.get(), EVP_CTRL_GCM_SET_TAG, kTagSize, Bytes(tag)) != 1 ||
      EVP_DecryptFinal_ex(cipher.get(), rest, &size) != 1)
    return false;
  value.assign(plain.text);
  return true;
}

}  // namespace crossdesk::portable
