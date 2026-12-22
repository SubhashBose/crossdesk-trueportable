#include "portable/temporary_service.h"

#include <windows.h>

#include <atomic>
#include <memory>
#include <type_traits>
#include <utility>

#include "platform/single_instance.h"
#include "rd_log.h"
#include "service_host.h"
#include "unattended_config.h"
#include "unattended_security.h"

namespace crossdesk::portable {
namespace {

std::atomic<bool> started_temporary{false};

constexpr DWORD kStopTimeoutMs = 5000;
constexpr DWORD kRemovalTimeoutMs = 5000;

using ServiceHandle =
    std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype(&CloseServiceHandle)>;

// Never keep the result: Windows removes a marked service only after every
// handle to it is closed.
ServiceHandle Open(DWORD access) {
  ServiceHandle manager(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT), CloseServiceHandle);
  return ServiceHandle(
      manager ? OpenServiceW(manager.get(), kCrossDeskServiceName, access) : nullptr,
      CloseServiceHandle);
}

// Changes nothing, but Windows refuses even that for a marked service.
bool MarkedForDeletion() {
  const auto service = Open(SERVICE_CHANGE_CONFIG);
  return service &&
         !ChangeServiceConfigW(service.get(), SERVICE_NO_CHANGE, SERVICE_NO_CHANGE,
                               SERVICE_NO_CHANGE, nullptr, nullptr, nullptr, nullptr, nullptr,
                               nullptr, nullptr) &&
         GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE;
}

bool MarkForDeletion() {
  const auto service = Open(DELETE);
  return service && (DeleteService(service.get()) ||
                     GetLastError() == ERROR_SERVICE_MARKED_FOR_DELETE);
}

ServiceRegistrationState Registration(const std::wstring& executable, bool& ours) {
  return QueryCrossDeskServiceRegistration(executable, nullptr, nullptr, &ours);
}

// Serializes with the service commands of the CLI and of Settings.
bool Lock(platform::SingleInstanceGuard& guard) {
  std::string reason;
  if (guard.TryAcquire(platform::InstanceRole::kServiceCli, reason) ==
      platform::InstanceResult::kAcquired) return true;
  LOG_WARN("Temporary service unchanged: another service command is active {}", reason);
  return false;
}

}  // namespace

TemporaryService::TemporaryService(std::wstring service_executable)
    : executable_(std::move(service_executable)) {
  // An enabled unattended host belongs to an installed CrossDesk.
  if (executable_.empty() || !IsAdministratorProcess() || IsUnattendedEnabled()) return;
  platform::SingleInstanceGuard command;
  if (!Lock(command)) return;

  bool ours = false;
  auto state = Registration(executable_, ours);
  if (ours && MarkedForDeletion()) {
    // Left by a run that has just ended or crashed. Its service may be about
    // to stop, so replace it instead of relying on it.
    StopCrossDeskService(kStopTimeoutMs);
    const auto deadline = GetTickCount64() + kRemovalTimeoutMs;
    while ((state = Registration(executable_, ours)) != ServiceRegistrationState::not_installed &&
           GetTickCount64() < deadline)
      Sleep(100);
  }
  if (state != ServiceRegistrationState::not_installed) return;

  const bool started =
      InstallCrossDeskService(executable_, SERVICE_DEMAND_START) && StartCrossDeskService();
  // Also after a failure, so that no half-configured service remains.
  const bool marked = MarkForDeletion();
  active_ = started && marked;
  started_temporary = active_;
  if (active_) {
    LOG_INFO("Temporary service started; Windows removes it when CrossDesk exits");
  } else {
    LOG_ERROR("Temporary service unavailable: started={}, marked for removal={}", started, marked);
  }
}

TemporaryService::~TemporaryService() {
  if (!active_) return;
  started_temporary = false;
  platform::SingleInstanceGuard command;
  if (!Lock(command)) return;
  bool ours = false;
  Registration(executable_, ours);
  if (ours && MarkedForDeletion()) StopCrossDeskService(kStopTimeoutMs);
}

bool TemporaryServiceActive() { return started_temporary && MarkedForDeletion(); }

}  // namespace crossdesk::portable
