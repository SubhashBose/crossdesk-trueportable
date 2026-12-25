// AES-256-GCM for the portable vault and the protected files.
#ifndef CROSSDESK_PORTABLE_SEALED_H_
#define CROSSDESK_PORTABLE_SEALED_H_

#include <optional>
#include <string>

namespace crossdesk::portable {

// Output is nonce, ciphertext and tag. The label is authenticated, so a sealed
// value cannot be used in another place.
std::optional<std::string> Seal(const std::string& key, const std::string& label,
                                const std::string& value);
bool Open(const std::string& key, const std::string& label, const std::string& sealed,
          std::string& value);

}  // namespace crossdesk::portable

#endif
