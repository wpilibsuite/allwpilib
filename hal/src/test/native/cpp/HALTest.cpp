// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/HAL.h"

#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/Errors.h"
#include "wpi/hal/Power.h"

namespace wpi::hal {
TEST_CASE("HALTest RuntimeType", "[hal]") {
  CHECK(HAL_RuntimeType::HAL_RUNTIME_SIMULATION == HAL_GetRuntimeType());
}

TEST_CASE("HALTest SystemcoreGettersClearStatus", "[hal]") {
  // Each getter should report success even if status holds an earlier error.
  auto check = [](auto getter) {
    int32_t status = HAL_PARAMETER_OUT_OF_RANGE;
    getter(&status);
    CHECK(status == HAL_SUCCESS);
  };
  check(HAL_GetSystemActive);
  check(HAL_GetBrownedOut);
  check(HAL_GetCommsDisableCount);
  check(HAL_GetBrownoutCount);
  check(HAL_GetCPUUtilization);
  check(HAL_GetRAMAvailable);
  check(HAL_GetStorageAvailable);
  check(HAL_GetVinVoltage);
  check(HAL_GetUserCurrent3V3);
  check(HAL_GetUserActive3V3);
  check(HAL_GetUserCurrentFaults3V3);
  check(HAL_GetCPUTemp);
}
}  // namespace wpi::hal
