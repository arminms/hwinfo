// Copyright Leon Freist

#pragma once

#include <hwinfo/error.h>
// clang-format off
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
// clang-format on

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "windows_error.h"
#include "windows_strings.h"

namespace hwinfo::internal {

inline result<std::vector<std::pair<std::string, double>>> pdh_instances(PDH_HCOUNTER counter) {
  DWORD size = 0;
  DWORD count = 0;
  auto status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, nullptr);
  if (status == ERROR_SUCCESS && count == 0) {
    return std::vector<std::pair<std::string, double>>{};
  }
  if (status != static_cast<PDH_STATUS>(PDH_MORE_DATA)) {
    return std::unexpected(win32_error(status, "PdhGetFormattedCounterArrayW"));
  }
  if (size == 0) {
    return std::vector<std::pair<std::string, double>>{};
  }
  std::vector<std::byte> buffer(size);
  auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
  status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, items);
  if (status != ERROR_SUCCESS) {
    return std::unexpected(win32_error(status, "PdhGetFormattedCounterArrayW"));
  }
  std::vector<std::pair<std::string, double>> result;
  result.reserve(count);
  for (DWORD i = 0; i < count; ++i) {
    if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA || items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) {
      result.emplace_back(to_utf8(items[i].szName), items[i].FmtValue.doubleValue);
    }
  }
  return result;
}

}  // namespace hwinfo::internal
