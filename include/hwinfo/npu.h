// Copyright Leon Freist

#pragma once

#include <hwinfo/detail/formatter.h>
#include <hwinfo/error.h>
#include <hwinfo/platform.h>
#include <hwinfo/uuid.h>

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <vector>

namespace hwinfo {

struct Npu {
  std::uint32_t index = 0;  // position in npus(); enumeration order can change
  std::string vendor{};
  std::string name{};
  std::uint32_t device_id = 0;
  Uuid uuid{};                          // driver-reported; not necessarily unique across devices
  std::optional<std::uint64_t> luid{};  // Windows adapter LUID; changes on reboot
  friend bool operator==(const Npu&, const Npu&) = default;
};

// Intel NPUs reported by the Level Zero runtime on Linux and Windows.
// Returns not_supported if the runtime is unavailable or on other platforms.
// The UUID is supplied by the driver and is not guaranteed to be unique.
[[nodiscard]] HWINFO_API result<std::vector<Npu>> npus();

inline std::string to_string(const Npu& npu) {
  if (npu.name.empty()) {
    return npu.vendor.empty() ? "unknown NPU" : npu.vendor + " NPU";
  }
  return npu.name;
}

}  // namespace hwinfo

template <>
struct std::formatter<hwinfo::Npu> : hwinfo::detail::to_string_formatter<hwinfo::Npu> {};
