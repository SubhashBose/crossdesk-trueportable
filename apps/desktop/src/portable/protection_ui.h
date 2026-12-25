// Hooks for the optional protection of the device's own files (protection.h).
// Outside portable Windows builds they do nothing.
#ifndef CROSSDESK_PORTABLE_PROTECTION_UI_H_
#define CROSSDESK_PORTABLE_PROTECTION_UI_H_

#include <windows.h>

namespace crossdesk::portable {

#if CROSSDESK_PORTABLE
// Call before the first private file is read. False: cancelled, exit now.
bool UnlockProtectedFiles();
// The tray menu items "Protect device key..." and "Check for updates
// automatically" (update_setting.h), ticked while they are on.
void AppendProtectionItem(HMENU menu);
void HandleProtectionItem(int command);
#else
inline void AppendProtectionItem(HMENU) {}
inline void HandleProtectionItem(int) {}
#endif

}  // namespace crossdesk::portable

#endif
