// Replaces common/credential_store.cpp in portable Windows builds, where saved
// passwords must stay in the application folder instead of Credential Manager.
#include "credential_store.h"

#include <chrono>

#include "path_manager.h"
#include "portable/master_password_dialog.h"
#include "portable/save_prompt.h"
#include "portable/vault.h"
#include "rd_log.h"

namespace crossdesk::portable {
Vault& PasswordVault() {
  // Never destroyed: a prompt thread may outlive static destruction.
  static auto& vault = *new Vault(
      PathManager("CrossDesk").GetConfigPath() / "vault.json",
      [](bool create, const Vault::Submit& submit) { return AskMasterPassword(create, submit); });
  return vault;
}

void AllowSavePrompt() { PasswordVault().AllowSavePrompt(); }
}  // namespace crossdesk::portable

namespace crossdesk::credential_store {
namespace {
using portable::Vault;
Vault& Store() { return portable::PasswordVault(); }
}  // namespace

bool Available(Purpose) { return true; }

bool Load(Purpose, const std::string& target, Secret& result, bool* missing) {
  using Mode = ScopedAccess::Mode;
  const auto mode = ScopedAccess::Current();
  // A click on a saved connection may ask again almost immediately. Automatic
  // reads wait longer, because one save performs several of them.
  const auto quiet = std::chrono::seconds(mode == Mode::SelectedConnection ? 1 : 10);
  const auto status = Store().Load(
      target, result.text, mode == Mode::Background ? Vault::Ask::background : Vault::Ask::wait,
      quiet);
  if (missing) *missing = status == Vault::Status::missing;
  if (status == Vault::Status::failed) LOG_WARN("Portable vault: cannot read entry");
  return status == Vault::Status::ok && !result.text.empty();
}

bool Save(Purpose, const std::string& target, const Secret& value) {
  const auto status = Store().Save(target, value.text);
  if (status == Vault::Status::failed) LOG_WARN("Portable vault: cannot save entry");
  return status == Vault::Status::ok;
}

bool Remove(Purpose, const std::string& target) {
  const auto status = Store().Remove(target);
  if (status == Vault::Status::failed) LOG_WARN("Portable vault: cannot remove entry");
  return status != Vault::Status::failed;
}

}  // namespace crossdesk::credential_store
