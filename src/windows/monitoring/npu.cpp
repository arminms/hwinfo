// Copyright Leon Freist

#include <algorithm>
#include <cstdint>
#include <memory>
#include <utility>

#include "internal/gpu_counters.h"
#include "internal/npu_monitor.h"
#include "internal/windows_error.h"
#include "internal/windows_pdh.h"

namespace hwinfo::internal::npu {

namespace {

class PdhSource final : public StatusSource {
 public:
  explicit PdhSource(std::uint64_t luid) : _luid(luid) {}
  ~PdhSource() override {
    if (_query) {
      PdhCloseQuery(_query);
    }
  }

  result<void> open() {
    auto status = PdhOpenQueryW(nullptr, 0, &_query);
    if (status != ERROR_SUCCESS) {
      return std::unexpected(win32_error(status, "PdhOpenQueryW"));
    }
    status = PdhAddEnglishCounterW(_query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &_counter);
    if (status != ERROR_SUCCESS) {
      return std::unexpected(win32_error(status, "PdhAddEnglishCounterW"));
    }
    status = PdhCollectQueryData(_query);
    if (status != ERROR_SUCCESS) {
      return std::unexpected(win32_error(status, "PdhCollectQueryData"));
    }
    return {};
  }

  result<NpuStatus> sample() override {
    if (const auto status = PdhCollectQueryData(_query); status != ERROR_SUCCESS) {
      return std::unexpected(win32_error(status, "PdhCollectQueryData"));
    }
    auto instances = pdh_instances(_counter);
    if (!instances) {
      return std::unexpected(instances.error());
    }
    auto utilization = gpu_counters::aggregate_engines(*instances, _luid).utilization;
    if (!utilization) {
      return std::unexpected(error{errc::not_supported, "no Windows NPU engine counters for this LUID"});
    }
    *utilization = std::clamp(*utilization, 0.0, 1.0);
    return NpuStatus{.utilization = utilization};
  }

 private:
  std::uint64_t _luid;
  PDH_HQUERY _query = nullptr;
  PDH_HCOUNTER _counter = nullptr;
};

}  // namespace

result<std::unique_ptr<StatusSource>> windows_source(const Npu& npu) {
  if (!npu.luid) {
    return std::unexpected(error{errc::not_supported, "NPU has no Windows adapter LUID"});
  }
  auto source = std::make_unique<PdhSource>(*npu.luid);
  if (auto opened = source->open(); !opened) {
    return std::unexpected(opened.error());
  }
  return source;
}

}  // namespace hwinfo::internal::npu
