// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <stdint.h>

#include <initializer_list>

#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/CTREPCM.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/Ports.h"
#include "wpi/hal/PowerDistribution.h"
#include "wpi/hal/REVPH.h"
#include "wpi/util/scope"

namespace {
void CheckAllocation(HAL_Handle (*initialize)(int32_t, int32_t, const char*,
                                              int32_t*),
                     void (*close)(HAL_Handle), int module) {
  int32_t status = 0;
  const int lastBus = HAL_GetNumCanBuses() - 1;
  for (int bus : {-1, lastBus + 1}) {
    CHECK(initialize(bus, module, nullptr, &status) == HAL_INVALID_HANDLE);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
    status = 0;
  }

  // An out-of-range module must not spill into the next bus.
  CHECK(initialize(1, module + 1, nullptr, &status) == HAL_INVALID_HANDLE);
  HAL_GetLastError(&status);
  CHECK(status == HAL_RESOURCE_OUT_OF_RANGE);
  status = 0;

  auto first = initialize(0, module, nullptr, &status);
  REQUIRE(status == 0);
  auto second = initialize(lastBus, module, nullptr, &status);
  wpi::util::scope_exit cleanup{[&] {
    close(first);
    close(second);
  }};
  REQUIRE(status == 0);
  REQUIRE(first != second);

  if (close == HAL_CleanPowerDistribution) {
    CHECK(HAL_GetPowerDistributionModuleNumber(second, &status) == module);
    CHECK(status == 0);
  }
  close(first);
  CHECK(initialize(lastBus, module, nullptr, &status) == HAL_INVALID_HANDLE);
  HAL_GetLastError(&status);
  CHECK(status == HAL_RESOURCE_IS_ALLOCATED);
  status = 0;
  first = initialize(0, module, nullptr, &status);
  REQUIRE(status == 0);
}
}  // namespace

TEST_CASE("CAN module allocation is scoped to the bus", "[hal][can]") {
  HAL_Initialize();
  SECTION("CTRE PCM") {
    CheckAllocation(HAL_InitializeCTREPCM, HAL_FreeCTREPCM, 62);
  }
  SECTION("REV PH") {
    CheckAllocation(HAL_InitializeREVPH, HAL_FreeREVPH, 63);
  }
  SECTION("CTRE PDP") {
    CheckAllocation(
        [](int32_t bus, int32_t id, const char* location, int32_t* status) {
          return HAL_InitializePowerDistribution(
              bus, id, HAL_POWER_DISTRIBUTION_CTRE, location, status);
        },
        HAL_CleanPowerDistribution, 62);
  }
  SECTION("REV PDH") {
    CheckAllocation(
        [](int32_t bus, int32_t id, const char* location, int32_t* status) {
          return HAL_InitializePowerDistribution(
              bus, id, HAL_POWER_DISTRIBUTION_REV, location, status);
        },
        HAL_CleanPowerDistribution, 63);
  }
}
