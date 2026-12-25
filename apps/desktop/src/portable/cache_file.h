// secure_cache*.enc holds this device's ID and access password, but upstream
// reads and writes it without private_file. In portable Windows builds these
// send it that way, so protected_files.h covers it. Elsewhere nothing changes.
#ifndef CROSSDESK_PORTABLE_CACHE_FILE_H_
#define CROSSDESK_PORTABLE_CACHE_FILE_H_

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

#include "common/private_file.h"

namespace crossdesk::portable {

#if defined(_WIN32) && CROSSDESK_PORTABLE
// Stands in for std::ifstream. Throws if the file exists but cannot be read,
// because a missing file makes CrossDesk create a new device identity.
class CacheInput : public std::istringstream {
 public:
  CacheInput(const std::filesystem::path& path, std::ios::openmode) {
    if (std::filesystem::exists(path)) str(private_file::Read(path));
    else setstate(std::ios::failbit);
  }
};

// The result of saving, or nothing when upstream should save the file itself.
inline std::optional<bool> SaveCache(const std::filesystem::path& path, const void* data,
                                     size_t size) try {
  std::filesystem::create_directories(path.parent_path());
  private_file::Write(path, std::string(static_cast<const char*>(data), size));
  return true;
} catch (const std::exception&) {
  return false;
}
#else
using CacheInput = std::ifstream;
inline std::optional<bool> SaveCache(const std::filesystem::path&, const void*, size_t) {
  return std::nullopt;
}
#endif

}  // namespace crossdesk::portable

#endif
