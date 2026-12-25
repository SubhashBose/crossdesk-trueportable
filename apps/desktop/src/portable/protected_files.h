// The files that identify this device, encrypted with the master password.
//
// Off by default. private_file_portable.cpp passes every private file through
// Load and Store, so upstream code keeps reading and writing plain contents.
// A process that did not unlock the vault can neither read an encrypted file
// nor replace it with a plain one.
#ifndef CROSSDESK_PORTABLE_PROTECTED_FILES_H_
#define CROSSDESK_PORTABLE_PROTECTED_FILES_H_

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>

namespace crossdesk::portable::protected_files {

enum class Mode {
  off,      // Plain files.
  sealing,  // Being turned on: reads both forms, writes encrypted files.
  on,       // Refuses plain files, so nobody can slip in their own.
  opening,  // Being turned off: reads both forms, writes plain files.
};

using Reader = std::function<std::string(const std::filesystem::path&)>;
using Writer = std::function<void(const std::filesystem::path&, const std::string&)>;

// Bytes that encryption adds to a file.
constexpr size_t kOverhead = 36;

// `root` is the data folder. `key` stays empty while the mode is off.
void Configure(const std::filesystem::path& root, const std::string& key, Mode mode);
Mode CurrentMode();
bool AnySealed(const std::filesystem::path& root);

// Both throw when the contents do not fit the mode.
std::string Load(const std::filesystem::path& path, const Reader& read_raw);
void Store(const std::filesystem::path& path, const std::string& text, const Writer& write_raw);

// Rewrites every protected file in the form that the mode writes. Here, `read`
// and `write` go through Load and Store. Returns the first error, or nothing.
std::string Convert(const Reader& read, const Writer& write);
// Reads every protected file. Returns the first error, or nothing.
std::string Check(const Reader& read);

}  // namespace crossdesk::portable::protected_files

#endif
