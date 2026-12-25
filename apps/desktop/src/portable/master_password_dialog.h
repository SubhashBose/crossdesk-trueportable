#ifndef CROSSDESK_PORTABLE_MASTER_PASSWORD_DIALOG_H_
#define CROSSDESK_PORTABLE_MASTER_PASSWORD_DIALOG_H_

#include <functional>
#include <string>

namespace crossdesk::portable {

enum class MasterPasswordUse {
  saved_passwords,
  start,      // Unlock the protected files. Waits for an answer without a limit.
  protect,    // Turn their protection on.
  unprotect,  // Turn it off.
};

// Native window on its own thread, independent of the Slint UI. Blocks the
// caller until it closes. An unanswered window cancels itself, except at
// start, so an unattended computer never keeps a running session waiting.
bool AskMasterPassword(bool create,
                       const std::function<std::string(const std::string&)>& submit,
                       MasterPasswordUse use = MasterPasswordUse::saved_passwords);

}  // namespace crossdesk::portable

#endif
