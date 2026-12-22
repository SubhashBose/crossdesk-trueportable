// Small machine-local values that the installed build keeps in the registry
// under HKCU\Software\CrossDesk. The portable build stores each one as a file
// in data\state\ instead. Losing one is harmless, so errors are not reported.
#ifndef CROSSDESK_PORTABLE_STATE_FILE_H_
#define CROSSDESK_PORTABLE_STATE_FILE_H_

#include <windows.h>

#include <cstring>  // For the callers, so upstream include lists stay unchanged.
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include "path_manager/path_manager.h"

namespace crossdesk::portable::state {

inline std::filesystem::path File(const std::wstring& name) {
  return PathManager("CrossDesk").GetConfigPath() / L"state" / (name + L".bin");
}

inline std::string Read(const std::wstring& name) {
  std::ifstream input(File(name), std::ios::binary);
  return {std::istreambuf_iterator<char>(input), {}};
}

inline bool Write(const std::wstring& name, const void* data, size_t size) {
  const auto path = File(name);
  std::error_code error;
  std::filesystem::create_directories(path.parent_path(), error);
  // The GUI and the session helper can both write. Never share a temporary.
  const auto temporary = path.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L"." +
                         std::to_wstring(GetCurrentThreadId()) + L".tmp";
  {
    std::ofstream output(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    output.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    output.close();
    if (output && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
      return true;
  }
  DeleteFileW(temporary.c_str());
  return false;
}

inline void Remove(const std::wstring& name) { DeleteFileW(File(name).c_str()); }

}  // namespace crossdesk::portable::state

#endif
