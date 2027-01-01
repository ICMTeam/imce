// SPDX-License-Identifier: Apache-2.0
// Tests of the device queries (CTX-F-RUNTIME A1). The expected device is an
// NVIDIA GPU of the compute capability the CUDA build targets, 8.6 (sm_86,
// ADR 0002); no GPU model is named here (M1 layer-end change): the claims
// name the device of their recorded runs.
#include "imce/foundation/runtime/device.h"

#include <gtest/gtest.h>

#include "imce/foundation/core/result.h"
#include "imce/foundation/core/status.h"
#include "test_spaces.h"

namespace {

using imce::ErrorCode;
using imce::internal_runtime_test::kDeviceBuild;

TEST(Device, CurrentDeviceIsAnSm86NvidiaGpuOrUnavailable) {
  const imce::Result<imce::DeviceInfo> device = imce::CurrentDevice();
  if (!kDeviceBuild) {
    ASSERT_FALSE(device.ok());
    EXPECT_EQ(device.status().code(), ErrorCode::kUnavailable);
    return;
  }
  ASSERT_TRUE(device.ok()) << imce::ErrorCodeName(device.status().code());
  EXPECT_NE(device->name().find("NVIDIA"), std::string_view::npos)
      << device->name();
  EXPECT_EQ(device->major(), 8);
  EXPECT_EQ(device->minor(), 6);
  EXPECT_GT(device->total_memory(), 0);
}

}  // namespace
