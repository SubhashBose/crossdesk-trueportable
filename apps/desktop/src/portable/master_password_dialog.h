#ifndef CROSSDESK_PORTABLE_MASTER_PASSWORD_DIALOG_H_
#define CROSSDESK_PORTABLE_MASTER_PASSWORD_DIALOG_H_

#include <functional>
#include <string>

namespace crossdesk::portable {

// Native window on its own thread, independent of the Slint UI. Blocks the
// caller until it closes. An unanswered window cancels itself, so an
// unattended computer never keeps the caller waiting.
bool AskMasterPassword(bool create,
                       const std::function<std::string(const std::string&)>& submit);

}  // namespace crossdesk::portable

#endif
