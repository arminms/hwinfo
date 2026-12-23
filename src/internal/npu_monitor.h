// Copyright Leon Freist

#pragma once

#include <hwinfo/monitoring.h>
#include <hwinfo/npu.h>

#include <memory>

namespace hwinfo::internal::npu {

class StatusSource {
 public:
  virtual ~StatusSource() = default;
  virtual result<NpuStatus> sample() = 0;
};

result<std::unique_ptr<StatusSource>> windows_source(const Npu& npu);

}  // namespace hwinfo::internal::npu
