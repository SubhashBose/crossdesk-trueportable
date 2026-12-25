// Portable builds contact the update server only when asked: the versions it
// offers are upstream's, without the changes of this one. The tray menu can
// turn the automatic checks on. Elsewhere they always run.
#ifndef CROSSDESK_PORTABLE_UPDATE_SETTING_H_
#define CROSSDESK_PORTABLE_UPDATE_SETTING_H_

namespace crossdesk::portable {

#if defined(_WIN32) && CROSSDESK_PORTABLE
// Cheap enough for every UI tick. Off until the user turns it on.
bool AutomaticUpdateChecks();
// Remembered in data\state. Stays as it was if it cannot be saved.
void SetAutomaticUpdateChecks(bool enabled);
#else
inline bool AutomaticUpdateChecks() { return true; }
#endif

}  // namespace crossdesk::portable

#endif
