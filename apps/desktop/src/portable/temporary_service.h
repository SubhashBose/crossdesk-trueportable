// Lock screen and UAC access for one run of the portable build.
//
// Run as administrator, CrossDesk registers its Windows service at launch and
// immediately marks it for deletion. Windows keeps a marked service running,
// and removes the registration as soon as the service stops. The service
// stops by itself when no CrossDesk process is left, so nothing stays behind
// after a crash either; after a power loss Windows removes it at startup.
//
// Without administrator rights, or when a service is already registered (for
// example from Settings > Lock Screen Service), this does nothing.
#ifndef CROSSDESK_PORTABLE_TEMPORARY_SERVICE_H_
#define CROSSDESK_PORTABLE_TEMPORARY_SERVICE_H_

#include <string>

namespace crossdesk::portable {

class TemporaryService {
 public:
  explicit TemporaryService(std::wstring service_executable);
  // Stops the service unless Settings has made it permanent meanwhile.
  ~TemporaryService();
  TemporaryService(const TemporaryService&) = delete;
  TemporaryService& operator=(const TemporaryService&) = delete;

  bool active() const { return active_; }

 private:
  std::wstring executable_;
  bool active_ = false;
};

// Whether this run's temporary service is still the registered one. Windows
// reports a service marked for deletion as disabled, which would otherwise
// look like a broken registration that needs repair.
bool TemporaryServiceActive();

}  // namespace crossdesk::portable

#endif
