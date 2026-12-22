// Cancelling the master password window declines the saves of one session, so
// its later history updates do not open the window again. Call this when the
// user starts something new that may save a password, to ask once more.
#ifndef CROSSDESK_PORTABLE_SAVE_PROMPT_H_
#define CROSSDESK_PORTABLE_SAVE_PROMPT_H_

namespace crossdesk::portable {

#if defined(_WIN32) && CROSSDESK_PORTABLE
void AllowSavePrompt();
#else
inline void AllowSavePrompt() {}
#endif

}  // namespace crossdesk::portable

#endif
