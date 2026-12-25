#include "portable/protection_ui.h"

#include <atomic>
#include <string>
#include <thread>

#include "path_manager.h"
#include "portable/master_password_dialog.h"
#include "portable/path_check.h"
#include "portable/protection.h"
#include "portable/update_setting.h"
#include "private_file.h"
#include "rd_log.h"

namespace crossdesk::portable {
namespace {
constexpr UINT kItem = 1090, kUpdateItem = 1091;  // Upstream uses 1001 and up.
std::atomic<bool> changing{false};

Protection& Files() {
  // Never destroyed, like the vault: the worker below may outlive main.
  static auto& files = *new Protection(PasswordVault(), PathManager("CrossDesk").GetConfigPath(),
                                       private_file::Read, private_file::Write);
  return files;
}

Vault::Prompt Window(MasterPasswordUse use) {
  return [use](bool create, const Vault::Submit& submit) {
    return AskMasterPassword(create, submit, use);
  };
}

void Report(const std::string& text, UINT icon) {
  MessageBoxA(nullptr, text.c_str(), "CrossDesk", MB_OK | MB_SETFOREGROUND | MB_TOPMOST | icon);
}

void Change() {
  const bool enable = !Protection::On();
  const auto result = enable ? Files().Enable(Window(MasterPasswordUse::protect))
                             : Files().Disable(Window(MasterPasswordUse::unprotect));
  switch (result) {
    case Protection::Result::cancelled:
      return;
    case Protection::Result::done:
      LOG_INFO("Device file protection: {}", enable ? "on" : "off");
      Report(enable ? "Protection is on. CrossDesk asks for the master password at every start.\n\n"
                      "Copies of the data folder made earlier are not protected. Delete them, and "
                      "change this device's access passwords if someone may have copied it."
                    : "Protection is off. CrossDesk starts without asking for the master password.",
             MB_ICONINFORMATION);
      return;
    case Protection::Result::failed:
    case Protection::Result::unfinished:
      LOG_WARN("Device file protection: {}", Files().error());
      Report(Files().error() + (result == Protection::Result::failed
                                    ? "\n\nNothing was changed."
                                    : "\n\nThe change is not finished. CrossDesk continues with it "
                                      "at the next start."),
             MB_ICONWARNING);
  }
}
}  // namespace

bool UnlockProtectedFiles() {
  if (!Files().Unlock(Window(MasterPasswordUse::start))) return false;
  // Not about protection, but main.cpp needs no second hook this way.
  WarnAboutLongPath();
  return true;
}

void AppendProtectionItem(HMENU menu) {
  AppendMenuW(menu, MF_STRING | (Protection::On() ? MF_CHECKED : MF_UNCHECKED), kItem,
              L"Protect device key...");
  AppendMenuW(menu, MF_STRING | (AutomaticUpdateChecks() ? MF_CHECKED : MF_UNCHECKED), kUpdateItem,
              L"Check for updates automatically");
}

void HandleProtectionItem(int command) {
  if (command == static_cast<int>(kUpdateItem)) {
    SetAutomaticUpdateChecks(!AutomaticUpdateChecks());
    return;
  }
  // The tray belongs to the UI thread, which must not wait for the window.
  if (command != static_cast<int>(kItem) || changing.exchange(true)) return;
  std::thread([] {
    try {
      Change();
    } catch (const std::exception& error) {
      LOG_WARN("Device file protection: {}", error.what());
      Report(error.what(), MB_ICONWARNING);
    }
    changing = false;
  }).detach();
}

}  // namespace crossdesk::portable
