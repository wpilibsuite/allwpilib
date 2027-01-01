// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/simulation/REVPHData.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/hal/Errors.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/REVPH.h"

TEST_CASE("REV PH simulation uses the CAN ID at both ends of the range",
          "[hal][mockdata]") {
  int module = GENERATE(0, 62);
  CAPTURE(module);
  REQUIRE(HAL_CheckREVPHModuleNumber(module));
  HALSIM_ResetREVPHData(module);

  int32_t status = 0;
  auto handle = HAL_InitializeREVPH(0, module, nullptr, &status);
  CHECK(status == 0);
  REQUIRE(handle != HAL_INVALID_HANDLE);
  CHECK(HALSIM_GetREVPHInitialized(module));

  HALSIM_SetREVPHCompressorOn(module, true);
  CHECK(HAL_GetREVPHCompressor(handle, &status));
  CHECK(status == 0);
  HALSIM_SetREVPHCompressorOn(module, false);
  CHECK_FALSE(HAL_GetREVPHCompressor(handle, &status));
  CHECK(status == 0);

  HAL_FreeREVPH(handle);
  CHECK_FALSE(HALSIM_GetREVPHInitialized(module));
  HALSIM_ResetREVPHData(module);
}

TEST_CASE("REV PH simulation rejects out-of-range CAN IDs", "[hal][mockdata]") {
  int module = GENERATE(-1, 63);
  CAPTURE(module);
  REQUIRE_FALSE(HAL_CheckREVPHModuleNumber(module));

  int32_t status = 0;
  auto handle = HAL_InitializeREVPH(0, module, nullptr, &status);
  CHECK(handle == HAL_INVALID_HANDLE);
  HAL_GetLastError(&status);
  CHECK(status == HAL_RESOURCE_OUT_OF_RANGE);
}
