#include "portable/protection.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>

#include "private_file.h"

namespace {
namespace fs = std::filesystem;
namespace files = crossdesk::portable::protected_files;
using crossdesk::portable::Protection;
using crossdesk::portable::Vault;
using files::Mode;
using Result = Protection::Result;
int failures = 0;

void Expect(bool ok, const std::string& what) {
  if (ok) return;
  std::cerr << "FAILED: " << what << '\n';
  ++failures;
}

struct FakeUser {
  std::string answer;  // Cancels when empty.
  int prompts = 0;
  bool created = false;
  Vault::Prompt Prompt() {
    return [this](bool create, const Vault::Submit& submit) {
      ++prompts;
      created = create;
      return !answer.empty() && submit(answer).empty();
    };
  }
};

std::string Contents(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), {}};
}
void Overwrite(const fs::path& path, const std::string& text) {
  crossdesk::private_file::EnsureDirectory(path.parent_path());
  crossdesk::private_file::Write(path, text);
}

// What private_file does in the portable build.
int writes_left = -1;  // Fails the write after this many. Negative: never.
std::string Read(const fs::path& path) {
  return files::Load(path, crossdesk::private_file::Read);
}
void Write(const fs::path& path, const std::string& text) {
  files::Store(path, text, [](const fs::path& target, const std::string& raw) {
    if (writes_left == 0) throw std::runtime_error("simulated crash");
    if (writes_left > 0) --writes_left;
    crossdesk::private_file::Write(target, raw);
  });
}

const std::map<std::string, std::string> kPlain = {
    {"trusted-devices/identity.json", "{\"trust_private_key\":\"SECRET-1\"}"},
    {"trusted-devices/devices.json", "{\"devices\":[\"SECRET-2\"]}"},
    {"identity.json", "{\"trust_private_key\":\"SECRET-old\"}"},
    {"lan/identity.json", "{\"verifier\":\"SECRET-3\"}"},
    {"lan/password-key", std::string("SECRET\0\r\n\x1a-4", 12)},
    {"server_identities.json", "{\"servers\":\"SECRET-5\"}"},
    {"secure_cache_v3.enc", std::string("\1\0\0\0SECRET-6", 12)},
    {"secure_cache_v2.enc", "SECRET-7"},
    {"secure_cache.enc", "SECRET-8"}};

// One data folder. Start() stands for a new process.
struct Folder {
  fs::path root;
  FakeUser user{"master"};
  Vault* vault = nullptr;
  Protection* protection = nullptr;

  explicit Folder(const fs::path& path) : root(path) {
    for (const auto& [name, text] : kPlain) Overwrite(root / name, text);
    Overwrite(root / "lan/private-key.pem", "PEM");
    Overwrite(root / "config.ini", "[Settings]");
  }
  // "ok", "cancelled" or the error.
  std::string Start(const std::string& answer = "master") {
    writes_left = -1;
    user = {answer};
    vault = new Vault(root / "vault.json", [](bool, const Vault::Submit&) { return false; });
    protection = new Protection(*vault, root, Read, Write);
    try {
      return protection->Unlock(user.Prompt()) ? "ok" : "cancelled";
    } catch (const std::exception& error) {
      return error.what();
    }
  }
  bool Readable() {
    for (const auto& [name, text] : kPlain) try {
        if (Read(root / name) != text) return false;
      } catch (const std::exception&) {
        return false;
      }
    return true;
  }
  int Leaks() {  // Number of files with a readable secret.
    int count = 0;
    for (const auto& entry : fs::recursive_directory_iterator(root))
      if (entry.is_regular_file() && Contents(entry.path()).find("SECRET") != std::string::npos)
        ++count;
    return count;
  }
};
constexpr int kFiles = 9;
bool Has(const std::string& text, const char* part) { return text.find(part) != text.npos; }
template <class Action>
bool Throws(Action action) {
  try { action(); } catch (const std::exception&) { return true; }
  return false;
}
}  // namespace

int main() {
  const auto base = fs::temp_directory_path() /
                    ("crossdesk-protection-test-" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  {  // Off: nothing changes and nothing is asked.
    Folder f(base / "off");
    Expect(f.Start() == "ok" && f.user.prompts == 0, "off never asks");
    Expect(!Protection::On() && f.Readable(), "off reads plain files");
    Write(f.root / "secure_cache.enc", "SECRET-8");
    Expect(f.Leaks() == kFiles && !fs::exists(f.root / "vault.json"), "off writes plain files");
  }
  {  // On, restart, off.
    Folder f(base / "cycle");
    f.Start();
    f.user.answer = "";
    Expect(f.protection->Enable(f.user.Prompt()) == Result::cancelled, "enabling can be cancelled");
    Expect(!Protection::On() && f.Leaks() == kFiles && !fs::exists(f.root / "vault.json"),
           "cancel changes nothing");
    f.user.answer = "master";
    Expect(f.protection->Enable(f.user.Prompt()) == Result::done && f.user.created, "enable");
    Expect(Protection::On() && f.Leaks() == 0 && f.Readable(), "everything is encrypted");
    Expect(Contents(f.root / "lan/private-key.pem") == "PEM" &&
               Contents(f.root / "config.ini") == "[Settings]", "other files are untouched");
    Write(f.root / "trusted-devices/devices.json", "SECRET-new");
    Expect(f.Leaks() == 0 && Read(f.root / "trusted-devices/devices.json") == "SECRET-new",
           "later writes are encrypted");
    Write(f.root / "trusted-devices/devices.json", kPlain.at("trusted-devices/devices.json"));

    Expect(f.Start("") == "cancelled" && f.user.prompts == 1, "start asks, and can be cancelled");
    Expect(f.Start("wrong") == "cancelled", "a wrong password does not start");
    Expect(!f.Readable() && f.Leaks() == 0, "nothing is readable then");
    Expect(Throws([&] { Write(f.root / "trusted-devices/identity.json", "{}"); }) &&
               Throws([&] { Write(f.root / "secure_cache_v3.enc", "new device"); }),
           "encrypted files cannot be replaced while locked");
    Expect(f.Start() == "ok" && f.user.prompts == 1 && !f.user.created && f.Readable(),
           "the right password starts");
    Expect(f.vault->Unlocked() && f.vault->Save("a", "x") == Vault::Status::ok,
           "saved passwords need no second prompt");

    f.user.answer = "wrong";
    Expect(f.protection->Disable(f.user.Prompt()) == Result::cancelled && f.Leaks() == 0,
           "turning off needs the password");
    f.user.answer = "master";
    Expect(f.protection->Disable(f.user.Prompt()) == Result::done && !Protection::On(), "disable");
    Expect(f.Leaks() == kFiles && f.Readable(), "all files are plain again");
    for (const auto& [name, text] : kPlain)
      Expect(Contents(f.root / name) == text, "restored exactly: " + name);
    Expect(f.Start() == "ok" && f.user.prompts == 0 && f.Readable(), "and start asks no more");
    std::string value;
    Expect(f.vault->Load("a", value, Vault::Ask::wait, std::chrono::milliseconds(0)) ==
               Vault::Status::locked, "saved passwords stay in the vault");
  }
  // Interrupted after every possible number of files, in both directions.
  for (int count = 0; count < kFiles; ++count) {
    const auto at = " after " + std::to_string(count) + " files";
    Folder f(base / ("interrupted" + std::to_string(count)));
    f.Start();
    writes_left = count;
    Expect(f.protection->Enable(f.user.Prompt()) == Result::unfinished, "enable stops" + at);
    writes_left = -1;
    Expect(f.Readable() && f.Leaks() == kFiles - count, "still usable" + at);
    Expect(f.Start("") == "cancelled", "asks" + at);
    Expect(f.Start() == "ok" && f.Readable() && f.Leaks() == 0, "start finishes enabling" + at);
    Overwrite(f.root / "secure_cache.enc", "SECRET-8");
    Expect(Has(f.Start(), "not encrypted"), "then plain files are refused" + at);
    fs::remove(f.root / "secure_cache.enc");
    Expect(f.Start() == "ok", "a removed file does not block the start");
    Write(f.root / "secure_cache.enc", "SECRET-8");
    writes_left = count;
    Expect(f.protection->Disable(f.user.Prompt()) == Result::unfinished, "disable stops" + at);
    writes_left = -1;
    Expect(f.Readable() && f.Leaks() == count, "still usable, disabling" + at);
    Expect(f.Start() == "ok" && f.user.prompts == 1 && f.Readable() && f.Leaks() == kFiles &&
               !Protection::On(), "start finishes disabling" + at);
  }
  {  // Someone with write access to the folder.
    Folder f(base / "attack");
    f.Start();
    f.protection->Enable(f.user.Prompt());
    const auto devices = f.root / "trusted-devices/devices.json";
    const auto identity = f.root / "trusted-devices/identity.json";
    const auto original = Contents(devices);
    Overwrite(devices, "{\"devices\":[\"attacker\"]}");
    Expect(Throws([&] { Read(devices); }), "a plain list is refused while running");
    Expect(Has(f.Start(), "devices.json is not encrypted"), "and at start");
    Overwrite(devices, Contents(identity));
    Expect(Has(f.Start(), "damaged"), "another encrypted file is refused");
    auto damaged = original;
    damaged[damaged.size() / 2] ^= 1;
    Overwrite(devices, damaged);
    Expect(Has(f.Start(), "damaged"), "a changed file is refused");
    Overwrite(devices, original);
    auto vault = Contents(f.root / "vault.json");
    const auto good = vault;
    // Removing the record must not make plain files acceptable.
    const auto from = vault.find("\"protection\"");
    const auto to = vault.find('\n', from);
    vault.erase(from, to - from);
    if (const auto comma = vault.rfind(',', from); vault.find('"', comma) == vault.npos ||
        vault.find_first_not_of(" \n", comma + 1) == vault.find('}', comma)) vault.erase(comma, 1);
    Overwrite(f.root / "vault.json", vault);
    Overwrite(devices, "{\"devices\":[\"attacker\"]}");
    Expect(Has(f.Start(), "not encrypted"), "removing the record does not turn it off");
    Overwrite(devices, original);
    Expect(f.Start() == "ok" && f.user.prompts == 1 && Protection::On(), "the record is restored");
    Overwrite(f.root / "vault.json", good);
    Expect(f.Start() == "ok", "the original vault still works");
  }
  {  // Lost or foreign vault: report it, and never replace anything.
    Folder f(base / "lost"), other(base / "other");
    other.Start();
    other.protection->Enable(other.user.Prompt());
    f.Start();
    f.protection->Enable(f.user.Prompt());
    const auto identity = Contents(f.root / "trusted-devices/identity.json");
    const auto vault = Contents(f.root / "vault.json");
    fs::remove(f.root / "vault.json");
    // Still running: saving a password must not create a new vault.
    f.user.answer = "new";
    Expect(f.vault->Confirm(f.user.Prompt()) == Vault::Status::locked &&
               !fs::exists(f.root / "vault.json"), "no new vault while files depend on the old one");
    Expect(Has(f.Start(), "vault.json is missing") && f.user.prompts == 0, "missing vault");
    fs::copy_file(other.root / "vault.json", f.root / "vault.json");
    Expect(Has(f.Start(), "another data\\vault.json"), "vault of another folder");
    Overwrite(f.root / "vault.json", "{ broken");
    Expect(Has(f.Start(), "cannot be read"), "damaged vault");
    Expect(Contents(f.root / "trusted-devices/identity.json") == identity, "files are left alone");
    Overwrite(f.root / "vault.json", vault);
    Expect(f.Start() == "ok" && f.Readable(), "restoring the vault recovers everything");
  }
  {  // Copies left by an interrupted save, in the forms both writers use.
    Folder f(base / "leftovers");
    f.Start();
    const fs::path old[] = {f.root / "lan/.write-00ff", f.root / "secure_cache_v3.enc.tmp-12-34"};
    for (const auto& path : old) {
      Overwrite(path, "SECRET");
      fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::minutes(5));
    }
    Overwrite(f.root / ".write-recent", "in use");
    f.protection->Enable(f.user.Prompt());
    Expect(f.Leaks() == 0 && fs::exists(f.root / ".write-recent"), "old plain copies are removed");
  }
  {  // A process that never unlocked, such as CrossDesk.exe --device-status.
    Folder f(base / "cli");
    f.Start();
    f.protection->Enable(f.user.Prompt());
    files::Configure({}, {}, Mode::off);
    const auto identity = f.root / "trusted-devices/identity.json";
    const auto before = Contents(identity);
    Expect(Throws([&] { Read(identity); }), "cannot read");
    Expect(Throws([&] { Write(identity, "{}"); }) && Contents(identity) == before, "or replace");
  }
  fs::remove_all(base);
  if (!failures) std::cout << "Portable protection tests passed\n";
  return failures ? 1 : 0;
}
