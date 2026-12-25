#include "portable/update_setting.h"

#include <atomic>
#include <string>

#include "portable/state_file.h"
#include "rd_log.h"

namespace crossdesk::portable {
namespace {
constexpr wchar_t kName[] = L"AutomaticUpdateChecks";
constexpr char kOn[] = "on", kOff[] = "off";

std::atomic<bool>& Enabled() {
  static std::atomic<bool> enabled{state::Read(kName) == kOn};
  return enabled;
}
}  // namespace

bool AutomaticUpdateChecks() { return Enabled(); }

void SetAutomaticUpdateChecks(bool enabled) {
  const std::string value = enabled ? kOn : kOff;
  if (!state::Write(kName, value.data(), value.size())) {
    LOG_WARN("Cannot save the setting for automatic update checks");
    return;
  }
  Enabled() = enabled;
  LOG_INFO("Automatic update checks: {}", value);
}

}  // namespace crossdesk::portable
