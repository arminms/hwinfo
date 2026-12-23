#include <gtest/gtest.h>
#include <hwinfo/monitoring.h>
#include <hwinfo/npu.h>

#include <cstdint>
#include <utility>

#ifdef _WIN32
#define FAKE_IMPORT extern "C" __declspec(dllimport)
#else
#define FAKE_IMPORT extern "C"
#endif

FAKE_IMPORT void fake_setup(int);
FAKE_IMPORT void fake_set_activity(std::uint64_t, std::uint64_t);

TEST(NpuBackend, FiltersDevicesAndSamplesCounter) {
  fake_setup(0);
  const auto devices = hwinfo::npus();
  ASSERT_TRUE(devices) << devices.error().message();
  ASSERT_EQ(devices->size(), 1u);
  EXPECT_EQ(devices->front().name, "Intel NPU");
  EXPECT_EQ(devices->front().index, 0u);
  hwinfo::NpuSampler sampler(devices->front());
  fake_set_activity(350, 2000);
  const auto status = sampler.sample();
  ASSERT_TRUE(status) << status.error().message();
  ASSERT_TRUE(status->utilization);
  EXPECT_DOUBLE_EQ(*status->utilization, 0.25);
  fake_set_activity(1, 3000);
  const auto reset = sampler.sample();
  ASSERT_TRUE(reset);
  EXPECT_FALSE(reset->utilization);
  fake_set_activity(2001, 4000);
  const auto capped = sampler.sample();
  ASSERT_TRUE(capped);
  ASSERT_TRUE(capped->utilization);
  EXPECT_DOUBLE_EQ(*capped->utilization, 1.0);
  hwinfo::NpuSampler moved(std::move(sampler));
  EXPECT_FALSE(sampler.sample());
}

TEST(NpuBackend, RejectsAmbiguousAndUnavailableSources) {
  for (const int scenario : {1, 2, 3}) {
    fake_setup(scenario);
    const auto devices = hwinfo::npus();
    ASSERT_TRUE(devices);
    hwinfo::NpuSampler sampler(devices->front());
    const auto status = sampler.sample();
    ASSERT_FALSE(status);
    EXPECT_EQ(status.error(), hwinfo::errc::not_supported);
  }
}

TEST(NpuBackend, ReportsCounterErrors) {
  fake_setup(4);
  const auto devices = hwinfo::npus();
  ASSERT_TRUE(devices);
  hwinfo::NpuSampler sampler(devices->front());
  const auto status = sampler.sample();
  ASSERT_FALSE(status);
  EXPECT_EQ(status.error(), hwinfo::errc::platform_error);
}

TEST(NpuBackend, FallsBackWhenModernInitializationIsUnsupported) {
  fake_setup(5);
  const auto devices = hwinfo::npus();
  ASSERT_TRUE(devices) << devices.error().message();
  ASSERT_EQ(devices->size(), 1u);
  hwinfo::NpuSampler sampler(devices->front());
  fake_set_activity(200, 2000);
  const auto status = sampler.sample();
  ASSERT_TRUE(status) << status.error().message();
  ASSERT_TRUE(status->utilization);
  EXPECT_DOUBLE_EQ(*status->utilization, 0.1);
}

#ifdef HWINFO_WINDOWS
TEST(NpuBackend, ReadsWindowsAdapterLuid) {
  fake_setup(6);
  const auto devices = hwinfo::npus();
  ASSERT_TRUE(devices);
  ASSERT_EQ(devices->size(), 1u);
  ASSERT_TRUE(devices->front().luid);
  EXPECT_EQ(*devices->front().luid, 0x12344u);
}
#endif
