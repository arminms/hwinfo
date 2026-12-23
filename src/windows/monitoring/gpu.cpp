// Copyright Leon Freist
// Author Leon Freist <freist@informatik.uni-freiburg.de>

#include <hwinfo/platform.h>

#ifdef HWINFO_WINDOWS

// clang-format off
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
// clang-format on
#include <hwinfo/monitoring.h>

#include <memory>

#include "internal/gpu_counters.h"
#include "internal/gpu_monitor.h"
#include "internal/windows_pdh.h"

#ifdef _MSC_VER
#pragma comment(lib, "pdh.lib")
#endif

namespace hwinfo::internal::gpu {

namespace {

// The "GPU Engine" and "GPU Adapter Memory" performance counters (Windows 10 1709+), as shown by Task Manager.
class PdhSource final : public StatusSource {
 public:
  explicit PdhSource(std::uint64_t luid) : _luid(luid) {
    if (PdhOpenQueryW(nullptr, 0, &_query) != ERROR_SUCCESS) {
      _query = nullptr;
      return;
    }
    if (PdhAddEnglishCounterW(_query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &_engines) != ERROR_SUCCESS) {
      _engines = nullptr;
    }
    if (PdhAddEnglishCounterW(_query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &_memory) != ERROR_SUCCESS) {
      _memory = nullptr;
    }
    PdhCollectQueryData(_query);  // baseline: utilization is a rate between two collections
  }
  PdhSource(const PdhSource&) = delete;
  PdhSource& operator=(const PdhSource&) = delete;
  ~PdhSource() override {
    if (_query != nullptr) {
      PdhCloseQuery(_query);
    }
  }

  void sample(GpuStatus& status) override {
    if (_query == nullptr || PdhCollectQueryData(_query) != ERROR_SUCCESS) {
      return;
    }
    if (_engines != nullptr) {
      if (const auto instances = pdh_instances(_engines)) {
        const auto load = gpu_counters::aggregate_engines(*instances, _luid);
        fill(status.utilization, load.utilization);
        fill(status.video_utilization, load.video_utilization);
      }
    }
    if (_memory != nullptr) {
      if (const auto instances = pdh_instances(_memory)) {
        if (const auto bytes = gpu_counters::adapter_memory(*instances, _luid)) {
          fill(status.memory_used, std::optional(Bytes{*bytes}));
        }
      }
    }
  }

 private:
  std::uint64_t _luid;
  PDH_HQUERY _query = nullptr;
  PDH_HCOUNTER _engines = nullptr;
  PDH_HCOUNTER _memory = nullptr;
};

}  // namespace

std::unique_ptr<StatusSource> os_source(const Gpu& gpu) {
  if (!gpu.luid) {
    return nullptr;
  }
  auto source = std::make_unique<PdhSource>(*gpu.luid);
  return source;
}

bool is_suspended(const Gpu&) { return false; }

}  // namespace hwinfo::internal::gpu

#endif  // HWINFO_WINDOWS
