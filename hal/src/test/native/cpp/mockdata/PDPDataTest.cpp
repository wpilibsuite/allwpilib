// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string>

#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/Errors.h"
#include "wpi/hal/PowerDistribution.h"
#include "wpi/hal/simulation/PowerDistributionData.h"
#include "wpi/util/scope"

namespace wpi::hal {

std::string gTestPdpCallbackName;
HAL_Value gTestPdpCallbackValue;

void TestPdpInitializationCallback(const char* name, void* param,
                                   const struct HAL_Value* value) {
  gTestPdpCallbackName = name;
  gTestPdpCallbackValue = *value;
}

TEST_CASE("PdpSimTest PdpInitialization", "[hal][mockdata]") {
  const int INDEX_TO_TEST = 1;

  int callbackParam = 0;
  int callbackId = HALSIM_RegisterPowerDistributionInitializedCallback(
      INDEX_TO_TEST, &TestPdpInitializationCallback, &callbackParam, false);
  REQUIRE(0 != callbackId);

  int32_t status = 0;

  gTestPdpCallbackName = "Unset";
  auto handle = HAL_InitializePowerDistribution(
      0, INDEX_TO_TEST, HAL_POWER_DISTRIBUTION_CTRE, nullptr, &status);
  CHECK(0 == status);
  CHECK("Initialized" == gTestPdpCallbackName);
  HALSIM_CancelPowerDistributionInitializedCallback(INDEX_TO_TEST, callbackId);
  HAL_CleanPowerDistribution(handle);
  CHECK_FALSE(HALSIM_GetPowerDistributionInitialized(INDEX_TO_TEST));
}

TEST_CASE("Power distribution simulation honors the module type",
          "[hal][mockdata]") {
  auto checkModule = [](HAL_PowerDistributionType type, int module,
                        int channels) {
    int32_t status = 0;
    auto handle =
        HAL_InitializePowerDistribution(0, module, type, nullptr, &status);
    REQUIRE(status == 0);
    wpi::util::scope_exit cleanup{[&] {
      HAL_CleanPowerDistribution(handle);
      HALSIM_ResetPowerDistributionData(module);
    }};

    CHECK(HAL_GetPowerDistributionType(handle, &status) == type);
    CHECK(HAL_GetPowerDistributionNumChannels(handle, &status) == channels);
    CHECK(HAL_CheckPowerDistributionChannel(handle, channels - 1));
    CHECK_FALSE(HAL_CheckPowerDistributionChannel(handle, channels));

    HALSIM_SetPowerDistributionCurrent(module, 15, 2.0);
    HALSIM_SetPowerDistributionCurrent(module, 23, 4.0);
    double currents[24]{};
    HAL_GetPowerDistributionAllChannelCurrents(handle, currents, 24, &status);
    CHECK(currents[15] == 2.0);
    CHECK(currents[23] == (channels == 24 ? 4.0 : 0.0));
    CHECK(HAL_GetPowerDistributionTotalCurrent(handle, &status) ==
          (channels == 24 ? 6.0 : 2.0));
    CHECK(status == 0);
    HAL_GetPowerDistributionChannelCurrent(handle, channels, &status);
    CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  };

  SECTION("CTRE PDP") {
    checkModule(HAL_POWER_DISTRIBUTION_CTRE, 2, 16);
  }
  SECTION("REV PDH") {
    checkModule(HAL_POWER_DISTRIBUTION_REV, 2, 24);
  }
  SECTION("Highest REV PDH CAN ID") {
    checkModule(HAL_POWER_DISTRIBUTION_REV, 63, 24);
  }
  SECTION("Automatic selects the default CTRE PDP") {
    int32_t status = 0;
    auto handle = HAL_InitializePowerDistribution(
        0, HAL_DEFAULT_POWER_DISTRIBUTION_MODULE,
        HAL_POWER_DISTRIBUTION_AUTOMATIC, nullptr, &status);
    REQUIRE(status == 0);
    CHECK(HAL_GetPowerDistributionModuleNumber(handle, &status) == 0);
    CHECK(HAL_GetPowerDistributionType(handle, &status) ==
          HAL_POWER_DISTRIBUTION_CTRE);
    CHECK(HAL_GetPowerDistributionNumChannels(handle, &status) == 16);
    CHECK(status == 0);
    HAL_CleanPowerDistribution(handle);
  }
}

}  // namespace wpi::hal
