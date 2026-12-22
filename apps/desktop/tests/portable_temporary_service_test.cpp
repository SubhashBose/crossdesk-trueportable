// Runs TemporaryService against the real Windows service manager.
//
// Needs an administrator, and refuses to run where a CrossDesk service is
// already registered. The test program is also the service it registers. The
// functions below stand in for service_host.cpp, which needs the whole
// application; they make the same service manager calls.
#include "portable/temporary_service.h"

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <memory>
#include <string>

#include "platform/single_instance.h"
#include "service_host.h"

namespace {
bool administrator = true;
bool unattended = false;
bool service_broken = false;
int failures = 0;

void Expect(bool ok, const char* what) {
  std::printf("%s  %s\n", ok ? "ok    " : "FAILED", what);
  if (!ok) ++failures;
}

struct Service {
  SC_HANDLE manager = nullptr;
  SC_HANDLE handle = nullptr;
  explicit Service(DWORD access) {
    manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT | SC_MANAGER_CREATE_SERVICE);
    if (manager) handle = OpenServiceW(manager, crossdesk::kCrossDeskServiceName, access);
  }
  ~Service() {
    if (handle) CloseServiceHandle(handle);
    if (manager) CloseServiceHandle(manager);
  }
};

DWORD State() {
  Service service(SERVICE_QUERY_STATUS);
  SERVICE_STATUS status{};
  return service.handle && QueryServiceStatus(service.handle, &status) ? status.dwCurrentState : 0;
}
bool Running() { return State() == SERVICE_RUNNING || State() == SERVICE_START_PENDING; }
bool Exists() { return Service(SERVICE_QUERY_STATUS).handle != nullptr; }
bool Gone() {
  for (int i = 0; i < 100 && Exists(); ++i) Sleep(50);
  return !Exists();
}

SERVICE_STATUS_HANDLE status_handle = nullptr;
HANDLE stop_event = nullptr;
void Report(DWORD state) {
  SERVICE_STATUS status{};
  status.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
  status.dwCurrentState = state;
  status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP : 0UL;
  SetServiceStatus(status_handle, &status);
}
void WINAPI Control(DWORD control) {
  if (control == SERVICE_CONTROL_STOP) SetEvent(stop_event);
}
void WINAPI ServiceMain(DWORD, LPWSTR*) {
  stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  status_handle = RegisterServiceCtrlHandlerW(crossdesk::kCrossDeskServiceName, Control);
  Report(SERVICE_RUNNING);
  WaitForSingleObject(stop_event, INFINITE);
  Report(SERVICE_STOPPED);
}
}  // namespace

namespace crossdesk {
bool IsAdministratorProcess() { return administrator; }
bool IsUnattendedEnabled() { return unattended; }

ServiceRegistrationState QueryCrossDeskServiceRegistration(const std::wstring& binary, DWORD*,
                                                           DWORD*, bool* ours) {
  *ours = false;
  Service service(SERVICE_QUERY_CONFIG);
  if (!service.handle) return ServiceRegistrationState::not_installed;
  alignas(QUERY_SERVICE_CONFIGW) BYTE buffer[8192]{};
  auto* config = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buffer);
  DWORD needed = 0;
  if (!QueryServiceConfigW(service.handle, config, sizeof(buffer), &needed))
    return ServiceRegistrationState::query_failed;
  *ours = config->lpBinaryPathName == L"\"" + binary + L"\" --service";
  // The application also reports a disabled service as broken.
  return *ours && config->dwStartType != SERVICE_DISABLED ? ServiceRegistrationState::current
                                                          : ServiceRegistrationState::repair_required;
}

bool InstallCrossDeskService(const std::wstring& binary, DWORD start_type) {
  Service existing(SERVICE_CHANGE_CONFIG);
  const std::wstring command =
      L"\"" + binary + (service_broken ? L".missing\" --service" : L"\" --service");
  if (existing.handle)
    return ChangeServiceConfigW(existing.handle, SERVICE_NO_CHANGE, start_type, SERVICE_NO_CHANGE,
                                command.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr,
                                nullptr) != FALSE;
  SC_HANDLE created = CreateServiceW(existing.manager, kCrossDeskServiceName,
      kCrossDeskServiceDisplayName, SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, start_type,
      SERVICE_ERROR_NORMAL, command.c_str(), nullptr, nullptr, nullptr, nullptr, nullptr);
  if (created) CloseServiceHandle(created);
  return created != nullptr;
}

bool StartCrossDeskService() {
  Service service(SERVICE_START);
  return service.handle && StartServiceW(service.handle, 0, nullptr);
}

bool StopCrossDeskService(DWORD timeout_ms) {
  Service service(SERVICE_STOP | SERVICE_QUERY_STATUS);
  if (!service.handle) return true;
  SERVICE_STATUS status{};
  const auto deadline = GetTickCount64() + timeout_ms;
  while (GetTickCount64() < deadline) {
    if (!QueryServiceStatus(service.handle, &status)) return false;
    if (status.dwCurrentState == SERVICE_STOPPED) return true;
    ControlService(service.handle, SERVICE_CONTROL_STOP, &status);
    Sleep(50);
  }
  return false;
}

namespace platform {
SingleInstanceGuard::SingleInstanceGuard(std::string) {}
SingleInstanceGuard::~SingleInstanceGuard() {}
InstanceResult SingleInstanceGuard::TryAcquire(InstanceRole, std::string&) {
  return InstanceResult::kAcquired;
}
}  // namespace platform
}  // namespace crossdesk

int wmain(int argc, wchar_t* argv[]) {
  if (argc == 2 && !std::wcscmp(argv[1], L"--service")) {
    wchar_t name[] = L"CrossDeskService";
    SERVICE_TABLE_ENTRYW table[] = {{name, ServiceMain}, {nullptr, nullptr}};
    return StartServiceCtrlDispatcherW(table) ? 0 : 1;
  }
  using crossdesk::portable::TemporaryService;
  using crossdesk::portable::TemporaryServiceActive;
  wchar_t path[MAX_PATH];
  GetModuleFileNameW(nullptr, path, MAX_PATH);
  const std::wstring self = path;
  if (Exists()) {
    std::printf("A CrossDesk service is registered on this computer. Nothing was tested.\n");
    return 2;
  }

  administrator = false;
  { TemporaryService service(self); Expect(!service.active() && !TemporaryServiceActive() && !Exists(), "ordinary launch registers nothing"); }
  administrator = true;
  unattended = true;
  { TemporaryService service(self); Expect(!service.active() && !Exists(), "unattended host is left alone"); }
  unattended = false;

  {
    TemporaryService service(self);
    Expect(service.active() && Running(), "administrator launch starts the service");
    bool ours = false;
    const auto state =
        crossdesk::QueryCrossDeskServiceRegistration(self, nullptr, nullptr, &ours);
    std::printf("note    Windows reports the marked service as %s\n",
                state == crossdesk::ServiceRegistrationState::current ? "enabled" : "disabled");
    Expect(ours && TemporaryServiceActive(), "the window can tell it from a broken service");
    Sleep(500);
    Expect(Running(), "it keeps running although marked for removal");
  }
  Expect(Gone() && !TemporaryServiceActive(), "exit removes it");

  // A crash skips the destructor; the service then stops by itself.
  new TemporaryService(self);
  Expect(Running(), "service before a crash");
  crossdesk::StopCrossDeskService(5000);
  Expect(Gone(), "after a crash it is removed once it stops");

  // Relaunch while the crashed run's service is still there.
  new TemporaryService(self);
  {
    TemporaryService service(self);
    Expect(service.active() && Running(), "relaunch replaces a leftover service");
  }
  Expect(Gone(), "and removes it on exit");

  {
    TemporaryService service(self);
    // What Settings does: stop, register, start.
    crossdesk::StopCrossDeskService(5000);
    Expect(Gone() && crossdesk::InstallCrossDeskService(self, SERVICE_DEMAND_START) &&
               crossdesk::StartCrossDeskService(),
           "Settings can make it permanent meanwhile");
    Expect(!TemporaryServiceActive(), "it then no longer counts as temporary");
  }
  Expect(Exists() && Running(), "exit keeps a permanent service");
  {
    TemporaryService service(self);
    Expect(!service.active() && Running(), "launch leaves a permanent service alone");
  }
  Expect(Exists() && Running(), "and so does the next exit");
  crossdesk::StopCrossDeskService(5000);
  {
    TemporaryService service(self + L".other");
    Expect(!service.active() && Exists(), "a service of another copy is left alone");
  }
  { Service service(DELETE); DeleteService(service.handle); }
  Expect(Gone(), "test service deleted");

  service_broken = true;
  { TemporaryService service(self); Expect(!service.active(), "a service that cannot start is reported"); }
  Expect(Gone(), "and is not left registered");

  std::printf(failures ? "%d checks failed\n" : "Temporary service tests passed\n", failures);
  return failures ? 1 : 0;
}
