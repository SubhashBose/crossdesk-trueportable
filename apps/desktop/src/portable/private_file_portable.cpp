// Replaces common/private_file.cpp in portable Windows builds.
//
// The original accepts only files owned by the current Windows account. That
// breaks a folder that moves between computers, and FAT/exFAT drives that have
// no permissions at all. Here, files simply follow the folder they are in.
#include "private_file.h"

#include <openssl/rand.h>
#include <windows.h>
#include <Aclapi.h>

#include <memory>
#include <stdexcept>
#include <system_error>

#include "portable/protected_files.h"

namespace crossdesk::private_file {
namespace {
constexpr size_t kMaxSize = 64 * 1024;
using FileHandle = std::unique_ptr<void, decltype(&CloseHandle)>;

void Require(bool ok, const char* error) {
  if (!ok) throw std::runtime_error(error);
}

std::wstring RandomSuffix() {
  unsigned char bytes[16];
  Require(RAND_bytes(bytes, sizeof(bytes)) == 1, "Secure random source unavailable");
  constexpr wchar_t hex[] = L"0123456789abcdef";
  std::wstring value;
  for (auto byte : bytes) {
    value += hex[byte >> 4];
    value += hex[byte & 15];
  }
  return value;
}

FileHandle OpenChecked(const std::filesystem::path& path, bool directory) {
  HANDLE file = CreateFileW(path.c_str(), directory ? FILE_READ_ATTRIBUTES : GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    throw std::system_error(GetLastError(), std::system_category(), "Cannot open private path");
  FileHandle handle(file, CloseHandle);
  BY_HANDLE_FILE_INFORMATION info{};
  Require(GetFileInformationByHandle(file, &info) &&
              !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT),
          "private path cannot be a reparse point");
  Require(((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == directory,
          "Unexpected private path type");
  return handle;
}

// Earlier portable versions restricted data\ to one Windows account. Return it
// to the permissions of its parent folder while that account still can.
void InheritPermissions(const std::filesystem::path& path) {
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, nullptr,
                            nullptr, nullptr, nullptr, &descriptor) != ERROR_SUCCESS)
    return;
  SECURITY_DESCRIPTOR_CONTROL control{};
  DWORD revision = 0;
  const bool restricted = GetSecurityDescriptorControl(descriptor, &control, &revision) &&
                          (control & SE_DACL_PROTECTED);
  LocalFree(descriptor);
  ACL empty{};
  if (!restricted || !InitializeAcl(&empty, sizeof(empty), ACL_REVISION)) return;
  auto name = path.wstring();
  // Best effort: the current account can already use the path either way.
  SetNamedSecurityInfoW(name.data(), SE_FILE_OBJECT,
                        DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION,
                        nullptr, nullptr, &empty, nullptr);
}
}  // namespace

unsigned long ReplaceTemporaryFile(const std::filesystem::path& temporary,
                                   const std::filesystem::path& target, bool write_through) {
  const DWORD flags = MOVEFILE_REPLACE_EXISTING | (write_through ? MOVEFILE_WRITE_THROUGH : 0);
  if (MoveFileExW(temporary.c_str(), target.c_str(), flags)) return ERROR_SUCCESS;
  const DWORD error = GetLastError();
  if (error == ERROR_ACCESS_DENIED) {
    HANDLE probe = CreateFileW(target.c_str(), DELETE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (probe != INVALID_HANDLE_VALUE) CloseHandle(probe);
    else if (GetLastError() == ERROR_SHARING_VIOLATION) return ERROR_SHARING_VIOLATION;
  }
  return error;
}

static void WriteRaw(const std::filesystem::path& path, const std::string& text) {
  const auto temporary = path.parent_path() / (L".write-" + RandomSuffix());
  HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    throw std::system_error(GetLastError(), std::system_category(), "Cannot create private file");
  DWORD written = 0;
  const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) &&
                  written == text.size() && FlushFileBuffers(file);
  DWORD error = ok ? ERROR_SUCCESS : GetLastError();
  CloseHandle(file);
  if (ok) error = ReplaceTemporaryFile(temporary, path);
  if (!ok || error != ERROR_SUCCESS) {
    DeleteFileW(temporary.c_str());
    throw std::system_error(error ? error : ERROR_WRITE_FAULT, std::system_category(),
                            "Cannot persist private file");
  }
}

static std::string ReadRaw(const std::filesystem::path& path) {
  InheritPermissions(path);
  const auto file = OpenChecked(path, false);
  LARGE_INTEGER size{};
  Require(GetFileSizeEx(file.get(), &size) && size.QuadPart >= 0 &&
              size.QuadPart <= static_cast<LONGLONG>(kMaxSize + portable::protected_files::kOverhead),
          "Invalid private file size");
  std::string contents(static_cast<size_t>(size.QuadPart), '\0');
  DWORD read = 0;
  if (!ReadFile(file.get(), contents.data(), static_cast<DWORD>(contents.size()), &read, nullptr))
    throw std::system_error(GetLastError(), std::system_category(), "Cannot read private file");
  Require(read == contents.size(), "Incomplete private file");
  return contents;
}

// Protected files are encrypted on disk only.
void Write(const std::filesystem::path& path, const std::string& text) {
  portable::protected_files::Store(path, text, WriteRaw);
}

std::string Read(const std::filesystem::path& path) {
  auto contents = portable::protected_files::Load(path, ReadRaw);
  Require(contents.size() <= kMaxSize, "Invalid private file size");
  return contents;
}

void EnsureDirectory(const std::filesystem::path& directory, bool) {
  std::filesystem::create_directories(directory);
  InheritPermissions(directory);
  OpenChecked(directory, true);
}

}  // namespace crossdesk::private_file
