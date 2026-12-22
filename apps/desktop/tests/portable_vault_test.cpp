#include "portable/vault.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

#include "private_file.h"

namespace {
using crossdesk::portable::Vault;
using Status = Vault::Status;
using Ask = Vault::Ask;
using namespace std::chrono_literals;
int failures = 0;

void Expect(bool ok, const char* what) {
  if (ok) return;
  std::cerr << "FAILED: " << what << '\n';
  ++failures;
}

// Stands in for the window: types `answer`, or cancels when it is empty.
struct FakeUser {
  std::string answer;
  std::atomic<int> prompts{0};
  std::atomic<bool> created{false};
  std::atomic<bool> hold{false};
  Vault::Prompt Prompt() {
    return [this](bool create, const Vault::Submit& submit) {
      ++prompts;
      created = create;
      while (hold) std::this_thread::sleep_for(1ms);
      return !answer.empty() && submit(answer).empty();
    };
  }
};

template <class Condition>
bool Eventually(Condition condition) {
  for (int i = 0; i < 5000; ++i) {
    if (condition()) return true;
    std::this_thread::sleep_for(2ms);
  }
  return false;
}

std::string Contents(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(input), {}};
}

// Vaults are leaked, as in the application, because prompts run detached.
Vault& Open(const std::filesystem::path& file, FakeUser& user) {
  return *new Vault(file, user.Prompt());
}
}  // namespace

int main() {
  const auto root = std::filesystem::temp_directory_path() /
                    ("crossdesk-vault-test-" + std::to_string(std::chrono::steady_clock::now()
                                                                  .time_since_epoch().count()));
  const auto file = root / "data" / "vault.json";
  std::string value;

  {  // Nothing saved: no prompt and no file, for every kind of access.
    auto& user = *new FakeUser{"master"};
    auto& vault = Open(file, user);
    Expect(vault.Load("a", value, Ask::wait, 0ms) == Status::missing, "absent entry is missing");
    Expect(vault.Load("a", value, Ask::background, 0ms) == Status::missing, "background absent");
    Expect(vault.Remove("a") == Status::missing, "removing an absent entry");
    Expect(user.prompts == 0, "no prompt without saved passwords");
    Expect(!std::filesystem::exists(file), "no vault file without saved passwords");
  }
  {  // First save: returns at once, readable immediately, written after Create.
    auto& user = *new FakeUser{"master"};
    user.hold = true;
    auto& vault = Open(file, user);
    Expect(vault.Save("a", "secret-a") == Status::ok, "first save is accepted");
    Expect(vault.Save("b", "secret-b") == Status::ok, "second save joins the same prompt");
    Expect(vault.Load("a", value, Ask::wait, 0ms) == Status::ok && value == "secret-a",
           "staged value is readable");
    Expect(!std::filesystem::exists(file), "nothing written before the password is chosen");
    user.hold = false;
    Expect(Eventually([&] { return Contents(file).find("\"b\"") != std::string::npos; }),
           "staged values are written");
    Expect(user.prompts == 1 && user.created, "one create prompt");
    Expect(Contents(file).find("secret") == std::string::npos, "no plaintext in the file");
    Expect(vault.Save("c", "secret-c") == Status::ok && user.prompts == 1, "no prompt once unlocked");
  }
  {  // Restart: a click unlocks once, and other entries follow without asking.
    auto& user = *new FakeUser{"master"};
    auto& vault = Open(file, user);
    Expect(vault.Load("z", value, Ask::wait, 0ms) == Status::missing && user.prompts == 0,
           "unsaved device never prompts, even with a vault");
    Expect(vault.Load("a", value, Ask::wait, 0ms) == Status::ok && value == "secret-a", "unlock a");
    Expect(!user.created, "existing vault asks to unlock");
    Expect(vault.Load("b", value, Ask::wait, 0ms) == Status::ok && value == "secret-b", "read b");
    Expect(user.prompts == 1, "unlocked until exit");
  }
  {  // Wrong password and cancel.
    auto& wrong = *new FakeUser{"Master"};
    auto& locked = Open(file, wrong);
    value = "unchanged";
    Expect(locked.Load("a", value, Ask::wait, 0ms) == Status::locked, "wrong password stays locked");
    Expect(value == "unchanged", "no output while locked");
    auto& cancel = *new FakeUser{};
    auto& vault = Open(file, cancel);
    Expect(vault.Load("a", value, Ask::wait, 10s) == Status::locked, "cancel stays locked");
    Expect(vault.Load("a", value, Ask::wait, 10s) == Status::locked, "still locked");
    Expect(cancel.prompts == 1, "cancel is not followed by another window");
    Expect(vault.Save("d", "secret-d") == Status::locked, "save after cancel reports failure");
    Expect(vault.Load("a", value, Ask::wait, 0ms) == Status::locked && cancel.prompts == 2,
           "a new click asks again");
  }
  {  // Background access never blocks and offers the window once.
    auto& user = *new FakeUser{"master"};
    user.hold = true;
    auto& vault = Open(file, user);
    Expect(vault.Load("a", value, Ask::background, 0ms) == Status::locked, "background is locked");
    Expect(vault.Load("b", value, Ask::background, 0ms) == Status::locked, "and stays so");
    Expect(vault.Remove("c") == Status::ok, "remove works while a window is open");
    user.hold = false;
    Expect(Eventually([&] { return vault.Unlocked(); }), "background prompt unlocks");
    Expect(vault.Load("a", value, Ask::background, 0ms) == Status::ok, "then background reads");
    Expect(vault.Load("c", value, Ask::wait, 0ms) == Status::missing, "removed entry stays removed");
    Expect(user.prompts == 1, "offered once");
  }
  {  // A sealed value cannot be moved to another device's entry.
    auto text = Contents(file);
    const auto a = text.find("\"a\""), b = text.find("\"b\"");
    text[a + 1] = 'b';
    text[b + 1] = 'a';
    crossdesk::private_file::Write(file, text);
    auto& user = *new FakeUser{"master"};
    auto& vault = Open(file, user);
    Expect(vault.Load("a", value, Ask::wait, 0ms) == Status::failed, "swapped entries are rejected");
  }
  {  // A damaged vault is reported and never replaced.
    crossdesk::private_file::Write(file, "{ broken");
    auto& user = *new FakeUser{"master"};
    auto& vault = Open(file, user);
    Expect(vault.Load("a", value, Ask::wait, 0ms) == Status::failed, "damaged file fails to load");
    Expect(vault.Save("a", "x") == Status::failed, "damaged file fails to save");
    Expect(vault.Remove("a") == Status::failed, "damaged file fails to remove");
    Expect(user.prompts == 0 && Contents(file) == "{ broken", "damaged file is left alone");
  }
  std::filesystem::remove_all(root);
  if (!failures) std::cout << "Portable vault tests passed\n";
  return failures ? 1 : 0;
}
