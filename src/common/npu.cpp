// Copyright Leon Freist

#include <hwinfo/monitoring.h>
#include <hwinfo/npu.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "internal/dynamic_library.h"
#include "internal/gpu_api/level_zero.h"
#include "internal/gpu_monitor.h"
#include "internal/npu_monitor.h"

namespace hwinfo {

namespace {

using namespace internal::ze;

#ifdef HWINFO_WINDOWS
#define HWINFO_NPU_ZE_CALL __cdecl
#else
#define HWINFO_NPU_ZE_CALL
#endif

constexpr std::int32_t device_type_vpu = 5;
constexpr std::uint32_t intel_vendor = 0x8086;
constexpr std::uint32_t npu_driver_flag = 2;
constexpr std::int32_t init_driver_type_desc = 0x20021;
constexpr std::int32_t sysman_device_properties = 1;
constexpr std::uint32_t unsupported_feature = 0x78000003;

struct InitDriverDesc {
  ze_structure_type_t stype;
  const void* next;
  std::uint32_t flags;
};

struct SysmanDeviceProperties {
  zes_structure_type_t stype;
  void* next;
  ze_device_properties_t core;
  std::uint32_t subdevices;
  char serial[ZES_STRING_PROPERTY_SIZE];
  char board[ZES_STRING_PROPERTY_SIZE];
  char brand[ZES_STRING_PROPERTY_SIZE];
  char model[ZES_STRING_PROPERTY_SIZE];
  char vendor[ZES_STRING_PROPERTY_SIZE];
  char driver[ZES_STRING_PROPERTY_SIZE];
};

using InitDrivers = ze_result_t(HWINFO_NPU_ZE_CALL*)(std::uint32_t*, ze_driver_handle_t*, InitDriverDesc*);
using SysmanProperties = ze_result_t(HWINFO_NPU_ZE_CALL*)(zes_device_handle_t, SysmanDeviceProperties*);

#undef HWINFO_NPU_ZE_CALL

error ze_error(ze_result_t code, std::string_view operation) {
  return error{errc::platform_error,
               std::format("{} failed (Level Zero 0x{:08x})", operation, static_cast<std::uint32_t>(code))};
}

internal::DynamicLibrary loader() {
  static const auto lib = internal::DynamicLibrary::open({
#ifdef HWINFO_WINDOWS
      "ze_loader.dll",
#elif defined(HWINFO_UNIX)
      "libze_loader.so.1",
      "libze_loader.so",
#endif
  });
  return lib;
}

template <typename Handle, typename Fn, typename... Args>
result<std::vector<Handle>> enumerate(std::string_view operation, Fn fn, Args... args) {
  std::uint32_t count = 0;
  if (const auto status = fn(args..., &count, static_cast<Handle*>(nullptr)); status != ZE_RESULT_SUCCESS) {
    return std::unexpected(ze_error(status, operation));
  }
  if (count == 0) {
    return std::vector<Handle>{};
  }
  std::vector<Handle> values(count);
  if (const auto status = fn(args..., &count, values.data()); status != ZE_RESULT_SUCCESS) {
    return std::unexpected(ze_error(status, operation));
  }
  if (count > values.size()) {
    return std::unexpected(error{errc::platform_error, std::format("{} returned too many handles", operation)});
  }
  values.resize(count);
  return values;
}

struct CoreApi {
  InitDrivers init_drivers = nullptr;
  zeInit_t init = nullptr;
  zeDriverGet_t driver_get = nullptr;
  zeDeviceGet_t device_get = nullptr;
  zeDeviceGetProperties_t properties = nullptr;
};

result<CoreApi> core_api() {
  const auto lib = loader();
  CoreApi api;
  if (!lib.load(api.device_get, "zeDeviceGet") || !lib.load(api.properties, "zeDeviceGetProperties")) {
    return std::unexpected(error{errc::not_supported, "Level Zero NPU runtime unavailable"});
  }
  lib.load(api.init_drivers, "zeInitDrivers");
  lib.load(api.init, "zeInit");
  lib.load(api.driver_get, "zeDriverGet");
  if (!api.init_drivers && (!api.init || !api.driver_get)) {
    return std::unexpected(error{errc::not_supported, "Level Zero NPU initialization unavailable"});
  }
  return api;
}

result<std::vector<ze_driver_handle_t>> npu_drivers(const CoreApi& api) {
  if (api.init_drivers) {
    InitDriverDesc desc{.stype = init_driver_type_desc, .next = nullptr, .flags = npu_driver_flag};
    bool unsupported = false;
    auto get = [&](std::uint32_t* count, ze_driver_handle_t* handles) {
      const auto status = api.init_drivers(count, handles, &desc);
      unsupported = static_cast<std::uint32_t>(status) == unsupported_feature;
      return status;
    };
    auto drivers = enumerate<ze_driver_handle_t>("zeInitDrivers", get);
    if (drivers || !unsupported) {
      return drivers;
    }
  }
  if (!api.init || !api.driver_get) {
    return std::unexpected(error{errc::not_supported, "legacy Level Zero NPU initialization unavailable"});
  }
  if (const auto status = api.init(npu_driver_flag); status != ZE_RESULT_SUCCESS) {
    return std::unexpected(ze_error(status, "zeInit"));
  }
  return enumerate<ze_driver_handle_t>("zeDriverGet", api.driver_get);
}

Uuid device_uuid(const ze_device_properties_t& properties) {
  Uuid uuid;
  std::ranges::copy(properties.uuid.id, uuid.bytes.begin());
  return uuid;
}

struct Sysman {
  zesDeviceEnum_t<zes_engine_handle_t> engines = nullptr;
  zesEngineGetProperties_t engine_properties = nullptr;
  zesEngineGetActivity_t activity = nullptr;
};

struct EngineSource {
  Sysman api;
  zes_engine_handle_t handle;
};

result<EngineSource> engine_source(const Npu& npu) {
  const auto core_devices = npus();
  if (!core_devices) {
    return std::unexpected(core_devices.error());
  }
  if (std::ranges::count_if(*core_devices, [&](const Npu& candidate) {
        return candidate.device_id == npu.device_id && candidate.uuid == npu.uuid;
      }) != 1) {
    return std::unexpected(error{errc::not_supported, "NPU has no unique Level Zero identity"});
  }
  const auto lib = loader();
  zesInit_t init = nullptr;
  zesDriverGet_t driver_get = nullptr;
  zesDeviceGet_t device_get = nullptr;
  SysmanProperties properties = nullptr;
  Sysman api;
  if (!lib.load(init, "zesInit") || !lib.load(driver_get, "zesDriverGet") || !lib.load(device_get, "zesDeviceGet") ||
      !lib.load(properties, "zesDeviceGetProperties") || !lib.load(api.engines, "zesDeviceEnumEngineGroups") ||
      !lib.load(api.engine_properties, "zesEngineGetProperties") || !lib.load(api.activity, "zesEngineGetActivity")) {
    return std::unexpected(error{errc::not_supported, "Level Zero Sysman engine monitoring unavailable"});
  }
  if (const auto status = init(0); status != ZE_RESULT_SUCCESS) {
    return std::unexpected(ze_error(status, "zesInit"));
  }
  auto drivers = enumerate<zes_driver_handle_t>("zesDriverGet", driver_get);
  if (!drivers) {
    return std::unexpected(drivers.error());
  }
  std::vector<zes_device_handle_t> matches;
  for (const auto driver : *drivers) {
    auto devices = enumerate<zes_device_handle_t>("zesDeviceGet", device_get, driver);
    if (!devices) {
      return std::unexpected(devices.error());
    }
    for (const auto device : *devices) {
      auto props = with_stype<SysmanDeviceProperties>(sysman_device_properties);
      props.core.stype = ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES;
      if (const auto status = properties(device, &props); status != ZE_RESULT_SUCCESS) {
        return std::unexpected(ze_error(status, "zesDeviceGetProperties"));
      }
      if (props.core.type == device_type_vpu && props.core.vendorId == intel_vendor &&
          props.core.deviceId == npu.device_id && device_uuid(props.core) == npu.uuid) {
        matches.push_back(device);
      }
    }
  }
  if (matches.size() != 1) {
    return std::unexpected(error{errc::not_supported, "NPU has no unique Sysman device"});
  }
  auto engines = enumerate<zes_engine_handle_t>("zesDeviceEnumEngineGroups", api.engines, matches.front());
  if (!engines) {
    return std::unexpected(engines.error());
  }
  zes_engine_handle_t all = nullptr;
  for (const auto engine : *engines) {
    auto props = with_stype<zes_engine_properties_t>(ZES_STRUCTURE_TYPE_ENGINE_PROPERTIES);
    if (const auto status = api.engine_properties(engine, &props); status != ZE_RESULT_SUCCESS) {
      return std::unexpected(ze_error(status, "zesEngineGetProperties"));
    }
    if (!props.onSubdevice) {
      if (props.type == ZES_ENGINE_GROUP_COMPUTE_ALL) {
        return EngineSource{api, engine};
      }
      if (props.type == ZES_ENGINE_GROUP_ALL && !all) {
        all = engine;
      }
    }
  }
  if (all) {
    return EngineSource{api, all};
  }
  return std::unexpected(error{errc::not_supported, "no NPU engine activity counter"});
}

}  // namespace

result<std::vector<Npu>> npus() {
#ifdef HWINFO_APPLE
  return std::unexpected(error{errc::not_supported, "Intel NPU detection on macOS"});
#else
  auto api = core_api();
  if (!api) {
    return std::unexpected(api.error());
  }
  auto drivers = npu_drivers(*api);
  if (!drivers) {
    return std::unexpected(drivers.error());
  }
  std::vector<Npu> result;
  for (const auto driver : *drivers) {
    auto devices = enumerate<ze_device_handle_t>("zeDeviceGet", api->device_get, driver);
    if (!devices) {
      return std::unexpected(devices.error());
    }
    for (const auto device : *devices) {
      auto props = with_stype<ze_device_properties_t>(ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES);
      if (const auto status = api->properties(device, &props); status != ZE_RESULT_SUCCESS) {
        return std::unexpected(ze_error(status, "zeDeviceGetProperties"));
      }
      if (props.type != device_type_vpu || props.vendorId != intel_vendor) {
        continue;
      }
      Npu npu{.index = static_cast<std::uint32_t>(result.size()),
              .vendor = "Intel",
              .name = std::string(props.name, std::find(std::begin(props.name), std::end(props.name), '\0')),
              .device_id = props.deviceId,
              .uuid = device_uuid(props)};
#ifdef HWINFO_WINDOWS
      auto luid = with_stype<ze_device_luid_ext_properties_t>(ZE_STRUCTURE_TYPE_DEVICE_LUID_EXT_PROPERTIES);
      auto extended = with_stype<ze_device_properties_t>(ZE_STRUCTURE_TYPE_DEVICE_PROPERTIES);
      extended.pNext = &luid;
      if (api->properties(device, &extended) == ZE_RESULT_SUCCESS) {
        std::uint64_t value = 0;
        for (std::size_t i = 0; i < 8; ++i) {
          value |= std::uint64_t{luid.luid[i]} << (8 * i);
        }
        if (value != 0) {
          npu.luid = value;
        }
      }
#endif
      result.push_back(std::move(npu));
    }
  }
  return result;
#endif
}

struct NpuSampler::State {
  result<EngineSource> source;
  internal::gpu::CounterRate rate;
#ifdef HWINFO_WINDOWS
  std::unique_ptr<internal::npu::StatusSource> windows;
#endif

  explicit State(const Npu& npu) : source(engine_source(npu)) {
    if (source) {
      zes_engine_stats_t stats{};
      if (const auto status = source->api.activity(source->handle, &stats); status != ZE_RESULT_SUCCESS) {
        source = std::unexpected(ze_error(status, "zesEngineGetActivity"));
      } else {
        rate.update(stats.activeTime, stats.timestamp);
      }
    }
#ifdef HWINFO_WINDOWS
    if (!source && npu.luid) {
      auto pdh = internal::npu::windows_source(npu);
      if (pdh) {
        windows = std::move(*pdh);
      } else {
        source = std::unexpected(pdh.error());
      }
    }
#endif
  }
};

NpuSampler::NpuSampler(const Npu& npu) : _state(std::make_unique<State>(npu)) {}
NpuSampler::NpuSampler(NpuSampler&&) noexcept = default;
NpuSampler& NpuSampler::operator=(NpuSampler&&) noexcept = default;
NpuSampler::~NpuSampler() = default;

result<NpuStatus> NpuSampler::sample() {
  if (!_state) {
    return std::unexpected(error{errc::not_supported, "moved-from NpuSampler"});
  }
#ifdef HWINFO_WINDOWS
  if (_state->windows) {
    return _state->windows->sample();
  }
#endif
  if (!_state->source) {
    return std::unexpected(_state->source.error());
  }
  zes_engine_stats_t stats{};
  if (const auto status = _state->source->api.activity(_state->source->handle, &stats); status != ZE_RESULT_SUCCESS) {
    return std::unexpected(ze_error(status, "zesEngineGetActivity"));
  }
  auto utilization = _state->rate.update(stats.activeTime, stats.timestamp);
  if (utilization) {
    *utilization = std::min(*utilization, 1.0);
  }
  return NpuStatus{.utilization = utilization};
}

}  // namespace hwinfo
