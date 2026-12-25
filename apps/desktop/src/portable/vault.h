// Password vault for the portable build.
//
// Saved passwords live in data/vault.json, encrypted with a key that only the
// master password can unwrap. Entry names are digests and stay readable, so
// "nothing is saved for this device" never needs the master password.
#ifndef CROSSDESK_PORTABLE_VAULT_H_
#define CROSSDESK_PORTABLE_VAULT_H_

#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>

namespace crossdesk::portable {

class Vault {
 public:
  // Returns an empty string when the password is accepted, otherwise a message.
  using Submit = std::function<std::string(const std::string& password)>;
  // Shows the master password window. Returns true once Submit accepted one.
  using Prompt = std::function<bool(bool create, const Submit& submit)>;
  enum class Status { ok, missing, locked, failed };
  enum class Ask {
    wait,        // Show the window and wait for the answer.
    background,  // Report locked now; offer the window once per run.
  };

  Vault(std::filesystem::path file, Prompt prompt);
  ~Vault();
  Vault(const Vault&) = delete;
  Vault& operator=(const Vault&) = delete;

  // Repeated automatic reads right after a cancelled prompt stay locked for
  // `quiet`, so one cancelled action cannot open several windows in a row.
  Status Load(const std::string& target, std::string& value, Ask ask,
              std::chrono::milliseconds quiet);
  // Never blocks on the user. While locked, the value is kept in memory and
  // written after the master password is entered, or dropped if it is not.
  // A dropped entry then reports locked until AllowSavePrompt.
  Status Save(const std::string& target, const std::string& value);
  // The user started something new: a declined save may open the window again.
  void AllowSavePrompt();
  // Does not need the master password.
  Status Remove(const std::string& target);

  bool Unlocked();

  // For the protected files (protection.h). Confirm shows `prompt` even when
  // the vault is already unlocked, and creates the master password if needed.
  Status Confirm(const Prompt& prompt);
  bool HasMasterPassword();
  // The state is encrypted too: nobody can change it without the password.
  Status LoadProtection(std::string& state);
  Status SaveProtection(const std::string& state);  // Empty removes it.
  std::string FileKey();                            // Empty while locked.

 private:
  using Clock = std::chrono::steady_clock;
  struct Document;

  bool ReadFile(Document& document) const;
  bool WriteFile(const Document& document) const;
  bool KeyMatches(const Document& document) const;
  std::string TryPassword(bool create, const std::string& password);
  // Gives up if a window was cancelled after `cancelled` was read.
  bool RunPrompt(std::chrono::milliseconds quiet, std::optional<unsigned> cancelled = {});
  void PromptInBackground(std::chrono::milliseconds quiet);
  void FlushStaged(Document& document);
  void DropStaged();
  void DeclineStaged();
  void ForgetKey();

  const std::filesystem::path file_;
  const Prompt prompt_;
  std::mutex prompt_mutex_;  // Held while a window is open. Taken before mutex_.
  std::mutex mutex_;         // Never held while waiting for the user.
  std::string key_;          // Empty while locked.
  std::string wrapped_key_;  // Identifies the vault file that key_ belongs to.
  std::map<std::string, std::string> staged_;
  bool prompt_pending_ = false;
  bool offered_ = false;
  Clock::time_point declined_{};
  bool protected_ = false;                 // Other files depend on this vault.
  unsigned cancelled_ = 0;                 // Number of cancelled windows.
  std::set<std::string> declined_saves_;  // Until AllowSavePrompt.
};

// The vault of this application, data/vault.json.
Vault& PasswordVault();

}  // namespace crossdesk::portable

#endif
