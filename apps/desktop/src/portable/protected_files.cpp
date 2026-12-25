#include "portable/protected_files.h"

#include <openssl/crypto.h>

#include <chrono>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <system_error>

#include "portable/sealed.h"

namespace crossdesk::portable::protected_files {
namespace {
constexpr char kHeader[] = "CDSEAL1\n";
constexpr size_t kHeaderSize = sizeof(kHeader) - 1;
static_assert(kOverhead == kHeaderSize + 12 + 16);
constexpr char kLabel[] = "crossdesk.portable-file.v1/";

// Not listed: lan/private-key.pem and certificate.pem. They only prove which
// computer this is to a direct IP client, and OpenSSL opens them by name.
constexpr const char* kFiles[] = {
    "trusted-devices/identity.json", "trusted-devices/devices.json",
    "identity.json",  // Where older versions kept the device key.
    "lan/identity.json", "lan/password-key", "server_identities.json",
    "secure_cache_v3.enc", "secure_cache_v2.enc", "secure_cache.enc"};

struct State {
  // Convert holds it across a read and a write, which lock it again.
  std::recursive_mutex mutex;
  std::filesystem::path root;
  std::string key;
  Mode mode = Mode::off;
};
State& Shared() {
  // Never destroyed: threads may still save while the process exits.
  static auto& state = *new State;
  return state;
}

bool IsSealed(const std::string& contents) {
  return contents.compare(0, kHeaderSize, kHeader) == 0;
}

bool IsSealedFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  std::string header(kHeaderSize, '\0');
  return input.read(header.data(), static_cast<std::streamsize>(kHeaderSize)) && IsSealed(header);
}

// Name relative to the data folder, or null for a file that is not protected.
const char* Find(const State& state, const std::filesystem::path& path) {
  if (state.root.empty()) return nullptr;
  const auto name = path.lexically_normal().lexically_relative(state.root).generic_string();
  for (const char* file : kFiles)
    if (name == file) return file;
  return nullptr;
}

std::string Label(const std::filesystem::path& path) {
  return (path.parent_path().filename() / path.filename()).string();
}

bool Exists(const std::filesystem::path& path) {
  std::error_code error;
  return std::filesystem::symlink_status(path, error).type() !=
         std::filesystem::file_type::not_found;
}

// An interrupted save can leave a plain copy behind. Skip recent files: another
// thread may be about to rename one.
void RemoveOldTemporaries(const std::filesystem::path& root) {
  const auto limit = std::filesystem::file_time_type::clock::now() - std::chrono::minutes(1);
  for (const char* folder : {"", "trusted-devices", "lan"}) {
    std::error_code error;
    std::filesystem::directory_iterator files(root / folder, error), end;
    while (!error && files != end) {
      const auto path = files->path();
      const auto name = path.filename().native();
      const std::filesystem::path write(".write-"), cache(".enc.tmp-");
      if (name.compare(0, write.native().size(), write.native()) == 0 ||
          name.find(cache.native()) != name.npos) {
        std::error_code ignored;
        const auto time = std::filesystem::last_write_time(path, ignored);
        if (!ignored && time < limit) std::filesystem::remove(path, ignored);
      }
      files.increment(error);
    }
  }
}

template <class Action>
std::string ForEachFile(const State& state, Action action) {
  std::string first;
  for (const char* file : kFiles) {
    const auto path = state.root / file;
    if (!Exists(path)) continue;
    try {
      action(path);
    } catch (const std::exception& error) {
      if (first.empty()) first = error.what();
    }
  }
  return first;
}
}  // namespace

void Configure(const std::filesystem::path& root, const std::string& key, Mode mode) {
  auto& state = Shared();
  std::lock_guard lock(state.mutex);
  OPENSSL_cleanse(state.key.data(), state.key.size());
  state.root = root.lexically_normal();
  state.key = key;
  state.mode = mode;
}

Mode CurrentMode() {
  auto& state = Shared();
  std::lock_guard lock(state.mutex);
  return state.mode;
}

bool AnySealed(const std::filesystem::path& root) {
  for (const char* file : kFiles)
    if (IsSealedFile(root / file)) return true;
  return false;
}

std::string Load(const std::filesystem::path& path, const Reader& read_raw) {
  auto& state = Shared();
  std::lock_guard lock(state.mutex);
  auto contents = read_raw(path);
  const char* name = Find(state, path);
  if (!IsSealed(contents)) {
    if (name && state.mode == Mode::on)
      throw std::runtime_error(Label(path) + " is not encrypted, although protection is on. "
                               "It may have been replaced.");
    return contents;
  }
  if (!name || state.key.empty())
    throw std::runtime_error(Label(path) + " is protected by the master password.");
  std::string text;
  if (!Open(state.key, std::string(kLabel) + name, contents.substr(kHeaderSize), text))
    throw std::runtime_error(Label(path) + " is damaged or belongs to another data\\vault.json.");
  return text;
}

void Store(const std::filesystem::path& path, const std::string& text, const Writer& write_raw) {
  auto& state = Shared();
  std::lock_guard lock(state.mutex);
  const char* name = Find(state, path);
  if (name && (state.mode == Mode::sealing || state.mode == Mode::on)) {
    const auto sealed = Seal(state.key, std::string(kLabel) + name, text);
    if (!sealed) throw std::runtime_error("Encryption is unavailable");
    write_raw(path, kHeader + *sealed);
    return;
  }
  if (state.key.empty() && IsSealedFile(path))
    throw std::runtime_error(Label(path) + " is protected by the master password.");
  write_raw(path, text);
}

std::string Convert(const Reader& read, const Writer& write) {
  auto& state = Shared();
  std::lock_guard lock(state.mutex);
  if (state.mode == Mode::sealing) RemoveOldTemporaries(state.root);
  return ForEachFile(state, [&](const std::filesystem::path& path) {
    auto text = read(path);
    write(path, text);
    OPENSSL_cleanse(text.data(), text.size());
  });
}

std::string Check(const Reader& read) {
  auto& state = Shared();
  std::lock_guard lock(state.mutex);
  return ForEachFile(state, [&](const std::filesystem::path& path) {
    auto text = read(path);
    OPENSSL_cleanse(text.data(), text.size());
  });
}

}  // namespace crossdesk::portable::protected_files
