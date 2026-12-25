#include "portable/path_check.h"

#include <windows.h>

#include <string>
#include <thread>

#include "path_manager.h"
#include "rd_log.h"

namespace crossdesk::portable {

void WarnAboutLongPath() {
  // In portable builds this is data\ next to CrossDesk.exe.
  const size_t length =
      PathManager("CrossDesk").GetCachePath().parent_path().native().size();
  if (length <= kMaxFolderLength) return;
  LOG_WARN("The path of the CrossDesk folder is too long for recent connections: {} of {}",
           length, kMaxFolderLength);
  std::thread([length] {
    const auto text =
        L"The path of the CrossDesk folder is too long (" + std::to_wstring(length) +
        L" characters, the limit is " + std::to_wstring(kMaxFolderLength) +
        L").\n\nRecent connections may be missing, and new ones may not be saved. "
        L"Everything else keeps working.\n\nTo fix this, exit CrossDesk from the tray icon. "
        L"Then move the folder that contains CrossDesk.exe to a shorter path, for example "
        L"C:\\CrossDesk. Your data moves with it.";
    MessageBoxW(nullptr, text.c_str(), L"CrossDesk",
                MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
  }).detach();
}

}  // namespace crossdesk::portable
