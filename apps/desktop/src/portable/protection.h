// Turns the encryption of the device's own files on and off (protected_files.h).
#ifndef CROSSDESK_PORTABLE_PROTECTION_H_
#define CROSSDESK_PORTABLE_PROTECTION_H_

#include <filesystem>
#include <string>

#include "portable/protected_files.h"
#include "portable/vault.h"

namespace crossdesk::portable {

class Protection {
 public:
  enum class Result {
    done,
    cancelled,
    failed,      // Nothing was changed.
    unfinished,  // Some files are left. The next start continues.
  };

  // `read` and `write` go through protected_files::Load and Store.
  Protection(Vault& vault, std::filesystem::path root, protected_files::Reader read,
             protected_files::Writer write);

  // Call once, before any protected file is used. Asks for the master password
  // only if protection is on. False when the user cancelled: the application
  // must exit then, because it would take the unreadable files for a new
  // device. Throws when the files cannot be used with this vault.
  bool Unlock(const Vault::Prompt& prompt);

  static bool On() { return protected_files::CurrentMode() != protected_files::Mode::off; }
  // Both ask for the master password, even when the vault is unlocked.
  Result Enable(const Vault::Prompt& prompt);
  Result Disable(const Vault::Prompt& prompt);

  const std::string& error() const { return error_; }

 private:
  Result Finish(protected_files::Mode mode);

  Vault& vault_;
  const std::filesystem::path root_;
  const protected_files::Reader read_;
  const protected_files::Writer write_;
  std::string error_;
};

}  // namespace crossdesk::portable

#endif
