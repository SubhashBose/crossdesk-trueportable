// Recent connections have the longest file names in data\. Windows refuses to
// open them when the CrossDesk folder itself already has a long path, while
// everything else keeps working. The list is then empty without any message.
#ifndef CROSSDESK_PORTABLE_PATH_CHECK_H_
#define CROSSDESK_PORTABLE_PATH_CHECK_H_

#include <cstddef>
#include <string_view>

namespace crossdesk::portable {

// MAX_PATH without the terminating zero.
inline constexpr size_t kMaxPathLength = 259;
inline constexpr size_t kSha256HexLength = 64;

// The longest name that thumbnail.cpp creates, including its temporary suffix:
// data\recent_servers\<server>\thumbnails\incoming-<controller>.json.tmp
inline constexpr size_t kLongestDataFile =
    std::string_view("\\data\\recent_servers\\").size() + kSha256HexLength +
    std::string_view("\\thumbnails\\incoming-").size() + kSha256HexLength +
    std::string_view(".json.tmp").size();

inline constexpr size_t kMaxFolderLength = kMaxPathLength - kLongestDataFile;

// Shows a warning if the folder of CrossDesk.exe has a longer path than that.
// Returns at once: after a crash nobody may be there to close the window.
void WarnAboutLongPath();

}  // namespace crossdesk::portable

#endif
