#include "portable/vault.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>

#include <nlohmann/json.hpp>
#include <optional>
#include <thread>
#include <utility>

#include "portable/sealed.h"
#include "private_file.h"

namespace crossdesk::portable {
namespace {
constexpr size_t kKeySize = 32, kSaltSize = 16;
// Version 1 parameters. Change them only together with the file version.
constexpr uint64_t kScryptN = 1 << 16, kScryptR = 8, kScryptP = 2;
constexpr uint64_t kScryptMemory = 96 * 1024 * 1024;
constexpr char kKeyLabel[] = "crossdesk.portable-vault.v1/key";
constexpr char kEntryLabel[] = "crossdesk.portable-vault.v1/entry/";
constexpr char kProtectionLabel[] = "crossdesk.portable-vault.v1/protection";
constexpr char kFileKeyLabel[] = "crossdesk.portable-vault.v1/files";
// private_file::Read refuses larger files. Never write one it cannot reopen.
constexpr size_t kMaxFileSize = 64 * 1024;

struct Wiped {
  std::string text;
  Wiped() = default;
  explicit Wiped(size_t size) : text(size, '\0') {}
  Wiped(const Wiped&) = delete;
  Wiped& operator=(const Wiped&) = delete;
  ~Wiped() { OPENSSL_cleanse(text.data(), text.size()); }
};

unsigned char* Bytes(std::string& text) {
  return reinterpret_cast<unsigned char*>(text.data());
}
const unsigned char* Bytes(const std::string& text) {
  return reinterpret_cast<const unsigned char*>(text.data());
}

std::string Hex(const std::string& bytes) {
  constexpr char digits[] = "0123456789abcdef";
  std::string text;
  text.reserve(bytes.size() * 2);
  for (unsigned char byte : bytes) {
    text += digits[byte >> 4];
    text += digits[byte & 15];
  }
  return text;
}

std::optional<std::string> Unhex(const std::string& text) {
  if (text.size() % 2 ||
      text.find_first_not_of("0123456789abcdef") != std::string::npos)
    return std::nullopt;
  const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  std::string bytes;
  for (size_t i = 0; i < text.size(); i += 2)
    bytes += static_cast<char>(digit(text[i]) << 4 | digit(text[i + 1]));
  return bytes;
}

bool Derive(const std::string& password, const std::string& salt, std::string& key) {
  return EVP_PBE_scrypt(password.data(), password.size(), Bytes(salt), salt.size(),
                        kScryptN, kScryptR, kScryptP, kScryptMemory,
                        Bytes(key), key.size()) == 1;
}
}  // namespace

struct Vault::Document {
  std::string salt;  // Empty until a master password has been chosen.
  std::string wrapped_key;
  std::map<std::string, std::string> entries;
  std::string protection;  // Sealed state. Empty while files are not protected.
};

Vault::Vault(std::filesystem::path file, Prompt prompt)
    : file_(std::move(file)), prompt_(std::move(prompt)) {}

Vault::~Vault() {
  ForgetKey();
  DropStaged();
}

void Vault::ForgetKey() {
  OPENSSL_cleanse(key_.data(), key_.size());
  key_.clear();
  wrapped_key_.clear();
}

void Vault::DropStaged() {
  for (auto& [_, value] : staged_) OPENSSL_cleanse(value.data(), value.size());
  staged_.clear();
}

void Vault::DeclineStaged() {
  for (const auto& [target, _] : staged_) declined_saves_.insert(target);
  DropStaged();
}

// False means the file exists but cannot be used. Callers must not replace it.
bool Vault::ReadFile(Document& document) const try {
  document = {};
  if (std::filesystem::symlink_status(file_).type() == std::filesystem::file_type::not_found)
    return true;
  const auto json = nlohmann::json::parse(private_file::Read(file_));
  if (json.at("version") != 1) return false;
  const auto salt = Unhex(json.at("salt").get<std::string>());
  const auto wrapped = Unhex(json.at("key").get<std::string>());
  if (!salt || salt->size() != kSaltSize || !wrapped) return false;
  document.salt = *salt;
  document.wrapped_key = *wrapped;
  for (const auto& [target, value] : json.at("entries").items()) {
    const auto sealed = Unhex(value.get<std::string>());
    if (!sealed) return false;
    document.entries.emplace(target, *sealed);
  }
  if (json.contains("protection")) {
    const auto sealed = Unhex(json.at("protection").get<std::string>());
    if (!sealed || sealed->empty()) return false;
    document.protection = *sealed;
  }
  return true;
} catch (const std::exception&) {
  return false;
}

bool Vault::WriteFile(const Document& document) const try {
  nlohmann::json json = {{"version", 1},
                         {"salt", Hex(document.salt)},
                         {"key", Hex(document.wrapped_key)},
                         {"entries", nlohmann::json::object()}};
  for (const auto& [target, sealed] : document.entries) json["entries"][target] = Hex(sealed);
  if (!document.protection.empty()) json["protection"] = Hex(document.protection);
  const auto text = json.dump(1);
  if (text.size() > kMaxFileSize) return false;
  private_file::EnsureDirectory(file_.parent_path());
  private_file::Write(file_, text);
  return true;
} catch (const std::exception&) {
  return false;
}

bool Vault::KeyMatches(const Document& document) const {
  return !key_.empty() && !document.salt.empty() && document.wrapped_key == wrapped_key_;
}

bool Vault::Unlocked() {
  std::lock_guard lock(mutex_);
  Document document;
  return ReadFile(document) && KeyMatches(document);
}

void Vault::FlushStaged(Document& document) {
  if (staged_.empty()) return;
  for (const auto& [target, value] : staged_)
    if (auto sealed = Seal(key_, kEntryLabel + target, value)) document.entries[target] = *sealed;
  if (WriteFile(document)) DropStaged();
}

std::string Vault::TryPassword(bool create, const std::string& password) {
  Document document;
  {
    std::lock_guard lock(mutex_);
    if (!ReadFile(document)) return "data\\vault.json cannot be read.";
  }
  Wiped derived(kKeySize), key(kKeySize);
  if (create) {
    if (password.empty()) return "Enter a master password.";
    // A new vault would replace the only key that opens the protected files.
    if (protected_) return "data\\vault.json is missing. Restore it, then try again.";
    if (!document.salt.empty()) return "A master password already exists. Close this window and retry.";
    document.salt.assign(kSaltSize, '\0');
    if (RAND_bytes(Bytes(document.salt), kSaltSize) != 1 ||
        RAND_bytes(Bytes(key.text), kKeySize) != 1 ||
        !Derive(password, document.salt, derived.text))
      return "Encryption is unavailable.";
    const auto wrapped = Seal(derived.text, kKeyLabel, key.text);
    if (!wrapped) return "Encryption is unavailable.";
    document.wrapped_key = *wrapped;
  } else {
    if (!Derive(password, document.salt, derived.text)) return "Encryption is unavailable.";
    if (!Open(derived.text, kKeyLabel, document.wrapped_key, key.text) ||
        key.text.size() != kKeySize)
      return "Wrong master password.";
  }

  std::lock_guard lock(mutex_);
  if (create) {
    if (!WriteFile(document)) return "Cannot write data\\vault.json.";
  } else {
    // Removals are allowed while the window is open. Do not bring them back.
    const auto wrapped = document.wrapped_key;
    if (!ReadFile(document) || document.wrapped_key != wrapped)
      return "data\\vault.json changed. Try again.";
  }
  ForgetKey();
  key_ = key.text;
  wrapped_key_ = document.wrapped_key;
  FlushStaged(document);
  return {};
}

bool Vault::RunPrompt(std::chrono::milliseconds quiet, std::optional<unsigned> cancelled) {
  std::lock_guard prompt_lock(prompt_mutex_);
  bool create = false;
  {
    std::lock_guard lock(mutex_);
    Document document;
    if (!ReadFile(document)) return false;
    // Another thread may have unlocked the vault while this one waited.
    if (KeyMatches(document)) return true;
    if (declined_ != Clock::time_point{} && Clock::now() - declined_ < quiet) return false;
    if (cancelled && *cancelled != cancelled_) return false;
    create = document.salt.empty();
  }
  const bool accepted =
      prompt_(create, [&](const std::string& password) { return TryPassword(create, password); });
  std::lock_guard lock(mutex_);
  if (accepted) {
    declined_ = {};
    declined_saves_.clear();
  } else {
    declined_ = Clock::now();
    ++cancelled_;
    DeclineStaged();
  }
  return accepted;
}

// Called with mutex_ held.
void Vault::PromptInBackground(std::chrono::milliseconds quiet) {
  if (prompt_pending_) return;
  prompt_pending_ = true;
  std::thread([this, quiet, cancelled = cancelled_] {
    const bool accepted = RunPrompt(quiet, cancelled);
    std::lock_guard lock(mutex_);
    prompt_pending_ = false;
    if (!accepted) {
      DeclineStaged();
      return;
    }
    // A value staged just after the window closed still has to be written.
    Document document;
    if (ReadFile(document) && KeyMatches(document)) FlushStaged(document);
  }).detach();
}

Vault::Status Vault::Load(const std::string& target, std::string& value, Ask ask,
                          std::chrono::milliseconds quiet) {
  for (int attempt = 0;; ++attempt) {
    {
      std::lock_guard lock(mutex_);
      if (const auto staged = staged_.find(target); staged != staged_.end()) {
        value = staged->second;
        return Status::ok;
      }
      Document document;
      if (!ReadFile(document)) return Status::failed;
      const auto entry = document.entries.find(target);
      if (entry == document.entries.end()) return Status::missing;
      if (KeyMatches(document))
        return Open(key_, kEntryLabel + target, entry->second, value) ? Status::ok
                                                                      : Status::failed;
      if (attempt) return Status::locked;
      if (ask == Ask::background) {
        if (!offered_) {
          offered_ = true;
          PromptInBackground(quiet);
        }
        return Status::locked;
      }
    }
    if (!RunPrompt(quiet)) return Status::locked;
  }
}

Vault::Status Vault::Save(const std::string& target, const std::string& value) {
  std::lock_guard lock(mutex_);
  Document document;
  if (!ReadFile(document)) return Status::failed;
  if (KeyMatches(document)) {
    const auto sealed = Seal(key_, kEntryLabel + target, value);
    if (!sealed) return Status::failed;
    document.entries[target] = *sealed;
    return WriteFile(document) ? Status::ok : Status::failed;
  }
  if (declined_saves_.count(target)) return Status::locked;
  auto& staged = staged_[target];
  OPENSSL_cleanse(staged.data(), staged.size());
  staged = value;
  PromptInBackground(std::chrono::milliseconds(0));
  return Status::ok;
}

Vault::Status Vault::Confirm(const Prompt& prompt) {
  std::lock_guard prompt_lock(prompt_mutex_);
  bool create = false;
  {
    std::lock_guard lock(mutex_);
    Document document;
    if (!ReadFile(document)) return Status::failed;
    create = document.salt.empty();
  }
  if (!prompt(create, [&](const std::string& password) { return TryPassword(create, password); }))
    return Status::locked;
  std::lock_guard lock(mutex_);
  declined_ = {};
  declined_saves_.clear();
  return Status::ok;
}

bool Vault::HasMasterPassword() {
  std::lock_guard lock(mutex_);
  Document document;
  return ReadFile(document) && !document.salt.empty();
}

Vault::Status Vault::LoadProtection(std::string& state) {
  std::lock_guard lock(mutex_);
  Document document;
  if (!ReadFile(document)) return Status::failed;
  if (document.protection.empty()) return Status::missing;
  protected_ = true;
  if (!KeyMatches(document)) return Status::locked;
  return Open(key_, kProtectionLabel, document.protection, state) ? Status::ok : Status::failed;
}

Vault::Status Vault::SaveProtection(const std::string& state) {
  std::lock_guard lock(mutex_);
  Document document;
  if (!ReadFile(document)) return Status::failed;
  if (!KeyMatches(document)) return Status::locked;
  document.protection.clear();
  if (!state.empty()) {
    const auto sealed = Seal(key_, kProtectionLabel, state);
    if (!sealed) return Status::failed;
    document.protection = *sealed;
  }
  if (!WriteFile(document)) return Status::failed;
  protected_ = !state.empty();
  return Status::ok;
}

std::string Vault::FileKey() {
  std::lock_guard lock(mutex_);
  if (key_.empty()) return {};
  std::string key(kKeySize, '\0');
  unsigned size = 0;
  if (!HMAC(EVP_sha256(), key_.data(), static_cast<int>(key_.size()),
            reinterpret_cast<const unsigned char*>(kFileKeyLabel), sizeof(kFileKeyLabel) - 1,
            Bytes(key), &size) || size != kKeySize)
    return {};
  return key;
}

void Vault::AllowSavePrompt() {
  std::lock_guard lock(mutex_);
  declined_saves_.clear();
}

Vault::Status Vault::Remove(const std::string& target) {
  std::lock_guard lock(mutex_);
  if (const auto staged = staged_.find(target); staged != staged_.end()) {
    OPENSSL_cleanse(staged->second.data(), staged->second.size());
    staged_.erase(staged);
  }
  Document document;
  if (!ReadFile(document)) return Status::failed;
  if (!document.entries.erase(target)) return Status::missing;
  return WriteFile(document) ? Status::ok : Status::failed;
}

}  // namespace crossdesk::portable
