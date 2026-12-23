// A minimal Level Zero loader for exercising NPU discovery and sampling without hardware.

#include <algorithm>
#include <cstdint>
#include <string_view>

#include "internal/gpu_api/level_zero.h"

#ifdef _WIN32
#define FAKE_API extern "C" __declspec(dllexport)
#define FAKE_CALL __cdecl
#else
#define FAKE_API extern "C" __attribute__((visibility("default")))
#define FAKE_CALL
#endif

using namespace hwinfo::internal::ze;

namespace {

int scenario = 0;
std::uint64_t busy = 100;
std::uint64_t time_us = 1000;

template <typename T>
T handle(std::uintptr_t value) {
  return reinterpret_cast<T>(value);
}

template <typename T>
ze_result_t list(std::uint32_t* count, T* output, std::uint32_t size) {
  if (!output) {
    *count = size;
  } else {
    const auto n = std::min(*count, size);
    for (std::uint32_t i = 0; i < n; ++i) {
      output[i] = handle<T>(i + 1);
    }
    *count = n;
  }
  return 0;
}

void fill_device(std::uintptr_t index, ze_device_properties_t* p) {
  p->type = index == 1 ? 1 : 5;
  p->vendorId = 0x8086;
  p->deviceId = index == 1 ? 0x1234 : 0x7d1d;
  p->uuid.id[0] = 42;
  const std::string_view name = index == 1 ? "GPU" : "Intel NPU";
  std::ranges::copy(name, p->name);
}

struct SysmanProperties {
  zes_structure_type_t stype;
  void* next;
  ze_device_properties_t core;
  std::uint32_t subdevices;
  char fields[6][ZES_STRING_PROPERTY_SIZE];
};

struct InitDesc {
  ze_structure_type_t stype;
  const void* next;
  std::uint32_t flags;
};

}  // namespace

FAKE_API void FAKE_CALL fake_setup(int value) {
  scenario = value;
  busy = 100;
  time_us = 1000;
}

FAKE_API void FAKE_CALL fake_set_activity(std::uint64_t value, std::uint64_t timestamp) {
  busy = value;
  time_us = timestamp;
}

FAKE_API ze_result_t FAKE_CALL zeInitDrivers(std::uint32_t* count, ze_driver_handle_t* drivers, InitDesc* desc) {
  if (desc->stype != 0x20021 || desc->flags != 2) {
    return 1;
  }
  if (scenario == 5) {
    return static_cast<ze_result_t>(0x78000003);
  }
  return list(count, drivers, 1);
}

FAKE_API ze_result_t FAKE_CALL zeInit(std::uint32_t flags) { return flags == 2 ? 0 : 1; }
FAKE_API ze_result_t FAKE_CALL zeDriverGet(std::uint32_t* count, ze_driver_handle_t* drivers) {
  return list(count, drivers, 1);
}

FAKE_API ze_result_t FAKE_CALL zeDeviceGet(ze_driver_handle_t, std::uint32_t* count, ze_device_handle_t* devices) {
  return list(count, devices, scenario == 1 ? 3 : 2);
}

FAKE_API ze_result_t FAKE_CALL zeDeviceGetProperties(ze_device_handle_t device, ze_device_properties_t* properties) {
  fill_device(reinterpret_cast<std::uintptr_t>(device), properties);
  if (scenario == 6 && properties->pNext) {
    auto* luid = static_cast<ze_device_luid_ext_properties_t*>(properties->pNext);
    if (luid->stype == ZE_STRUCTURE_TYPE_DEVICE_LUID_EXT_PROPERTIES) {
      luid->luid[0] = 0x44;
      luid->luid[1] = 0x23;
      luid->luid[2] = 0x01;
    }
  }
  return 0;
}

FAKE_API ze_result_t FAKE_CALL zesInit(std::uint32_t) { return 0; }
FAKE_API ze_result_t FAKE_CALL zesDriverGet(std::uint32_t* count, zes_driver_handle_t* drivers) {
  return list(count, drivers, 1);
}
FAKE_API ze_result_t FAKE_CALL zesDeviceGet(zes_driver_handle_t, std::uint32_t* count, zes_device_handle_t* devices) {
  return list(count, devices, scenario == 2 ? 3 : 2);
}
FAKE_API ze_result_t FAKE_CALL zesDeviceGetProperties(zes_device_handle_t device, SysmanProperties* properties) {
  fill_device(reinterpret_cast<std::uintptr_t>(device), &properties->core);
  return 0;
}
FAKE_API ze_result_t FAKE_CALL zesDeviceEnumEngineGroups(zes_device_handle_t, std::uint32_t* count,
                                                         zes_engine_handle_t* engines) {
  return list(count, engines, scenario == 3 ? 0 : 1);
}
FAKE_API ze_result_t FAKE_CALL zesEngineGetProperties(zes_engine_handle_t, zes_engine_properties_t* properties) {
  properties->type = ZES_ENGINE_GROUP_COMPUTE_ALL;
  return 0;
}
FAKE_API ze_result_t FAKE_CALL zesEngineGetActivity(zes_engine_handle_t, zes_engine_stats_t* stats) {
  if (scenario == 4) {
    return 0x1234;
  }
  stats->activeTime = busy;
  stats->timestamp = time_us;
  return 0;
}
