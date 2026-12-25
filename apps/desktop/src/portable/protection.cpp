#include "portable/protection.h"

#include <stdexcept>
#include <utility>

namespace crossdesk::portable {
namespace {
using protected_files::Mode;
using Status = Vault::Status;
constexpr char kSealing[] = "sealing", kOn[] = "on", kOpening[] = "opening";
}  // namespace

Protection::Protection(Vault& vault, std::filesystem::path root, protected_files::Reader read,
                       protected_files::Writer write)
    : vault_(vault), root_(std::move(root)), read_(std::move(read)), write_(std::move(write)) {}

bool Protection::Unlock(const Vault::Prompt& prompt) {
  protected_files::Configure(root_, {}, Mode::off);
  const bool sealed = protected_files::AnySealed(root_);
  std::string state;
  const auto before = vault_.LoadProtection(state);
  if (!sealed && (before == Status::missing || before == Status::failed)) return true;
  if (before == Status::failed)
    throw std::runtime_error("data\\vault.json cannot be read. Restore it from a backup.");
  if (!vault_.HasMasterPassword())
    throw std::runtime_error(
        "This device's files are protected by a master password, but data\\vault.json is missing. "
        "Restore it from a backup.");
  switch (vault_.Confirm(prompt)) {
    case Status::ok: break;
    case Status::locked: return false;
    default: throw std::runtime_error("data\\vault.json cannot be read.");
  }
  const auto status = vault_.LoadProtection(state);
  if (status == Status::missing) {
    // Encrypted files without the record: never fall back to accepting plain ones.
    state = kOn;
    if (vault_.SaveProtection(state) != Status::ok)
      throw std::runtime_error("Cannot write data\\vault.json.");
  } else if (status != Status::ok) {
    throw std::runtime_error("data\\vault.json was changed outside CrossDesk.");
  }
  const auto key = vault_.FileKey();
  if (key.empty()) throw std::runtime_error("Encryption is unavailable.");
  const auto mode = state == kOpening ? Mode::opening : state == kSealing ? Mode::sealing : Mode::on;
  protected_files::Configure(root_, key, mode);
  // CrossDesk continues without its trusted devices if it cannot read them.
  // Report a problem with any of the files here instead.
  if (const auto error = protected_files::Check(read_); !error.empty())
    throw std::runtime_error(error);
  // If this fails, the files stay usable in both forms until the next start.
  if (mode != Mode::on) Finish(mode);
  return true;
}

Protection::Result Protection::Finish(Mode mode) {
  error_ = protected_files::Convert(read_, write_);
  if (!error_.empty()) return Result::unfinished;
  const bool enable = mode == Mode::sealing;
  if (vault_.SaveProtection(enable ? kOn : "") != Status::ok) {
    error_ = "Cannot write data\\vault.json.";
    return Result::unfinished;
  }
  protected_files::Configure(root_, enable ? vault_.FileKey() : std::string{},
                             enable ? Mode::on : Mode::off);
  return Result::done;
}

Protection::Result Protection::Enable(const Vault::Prompt& prompt) {
  error_.clear();
  const auto status = vault_.Confirm(prompt);
  if (status == Status::locked) return Result::cancelled;
  const auto key = vault_.FileKey();
  // Record the change first. After a crash the next start knows what to finish.
  if (status != Status::ok || key.empty() || vault_.SaveProtection(kSealing) != Status::ok) {
    error_ = "Cannot use data\\vault.json.";
    return Result::failed;
  }
  protected_files::Configure(root_, key, Mode::sealing);
  return Finish(Mode::sealing);
}

Protection::Result Protection::Disable(const Vault::Prompt& prompt) {
  error_.clear();
  if (!vault_.HasMasterPassword()) {
    error_ = "data\\vault.json is missing.";
    return Result::failed;
  }
  const auto status = vault_.Confirm(prompt);
  if (status == Status::locked) return Result::cancelled;
  const auto key = vault_.FileKey();
  if (status != Status::ok || key.empty() || vault_.SaveProtection(kOpening) != Status::ok) {
    error_ = "Cannot use data\\vault.json.";
    return Result::failed;
  }
  protected_files::Configure(root_, key, Mode::opening);
  return Finish(Mode::opening);
}

}  // namespace crossdesk::portable
