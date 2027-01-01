// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "CANAPIInternal.hpp"
#include "wpi/hal/CANAPI.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/PowerDistribution.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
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

TEST_CASE("Power distribution stays initialized until the last handle closes",
          "[hal][mockdata]") {
  constexpr int module = 1;
  auto open = [](HAL_PowerDistributionType type) {
    int32_t status = 0;
    auto handle =
        HAL_InitializePowerDistribution(0, module, type, nullptr, &status);
    REQUIRE(status == 0);
    return handle;
  };

  auto first = open(HAL_POWER_DISTRIBUTION_REV);
  SECTION("Two handles to the same board") {
    auto second = open(HAL_POWER_DISTRIBUTION_REV);
    HAL_CleanPowerDistribution(first);
    HAL_CleanPowerDistribution(first);
    CHECK(HALSIM_GetPowerDistributionInitialized(module));
    HAL_CleanPowerDistribution(second);
  }
  SECTION("Two manufacturers at the same ID") {
    auto second = open(HAL_POWER_DISTRIBUTION_CTRE);
    HAL_CleanPowerDistribution(second);
    CHECK(HALSIM_GetPowerDistributionInitialized(module));
    HAL_CleanPowerDistribution(first);
  }
  SECTION("Resetting data leaves the handles open") {
    HALSIM_ResetPowerDistributionData(module);
    CHECK_FALSE(HALSIM_GetPowerDistributionInitialized(module));
    auto second = open(HAL_POWER_DISTRIBUTION_REV);
    HAL_CleanPowerDistribution(second);
    CHECK(HALSIM_GetPowerDistributionInitialized(module));
    HAL_CleanPowerDistribution(first);
  }
  SECTION("Resetting handles releases the slot") {
    HandleBase::ResetGlobalHandles();
    CHECK_FALSE(HALSIM_GetPowerDistributionInitialized(module));
    auto replacement = open(HAL_POWER_DISTRIBUTION_REV);
    HAL_CleanPowerDistribution(first);
    CHECK(HALSIM_GetPowerDistributionInitialized(module));
    HAL_CleanPowerDistribution(replacement);
  }
  CHECK_FALSE(HALSIM_GetPowerDistributionInitialized(module));
}

TEST_CASE("Power distribution simulation honors the module type",
          "[hal][mockdata]") {
  auto checkModule = [](HAL_PowerDistributionType type, int module,
                        int channels, int32_t channelError) {
    int32_t status = 0;
    auto handle =
        HAL_InitializePowerDistribution(0, module, type, nullptr, &status);
    REQUIRE(status == 0);
    wpi::util::scope_exit cleanup{[&] {
      HAL_CleanPowerDistribution(handle);
      HALSIM_ResetPowerDistributionData(module);
    }};

    CHECK(HAL_GetPowerDistributionModuleNumber(handle, &status) == module);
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
    HAL_GetPowerDistributionChannelCurrent(handle, -1, &status);
    CHECK(status == channelError);
    status = 0;
    HAL_GetPowerDistributionChannelCurrent(handle, channels, &status);
    CHECK(status == channelError);
  };

  SECTION("CTRE PDP") {
    checkModule(HAL_POWER_DISTRIBUTION_CTRE, 2, 16, HAL_PARAMETER_OUT_OF_RANGE);
  }
  SECTION("REV PDH at ID 0") {
    checkModule(HAL_POWER_DISTRIBUTION_REV, 0, 24, HAL_RESOURCE_OUT_OF_RANGE);
  }
  SECTION("REV PDH at ID 62") {
    checkModule(HAL_POWER_DISTRIBUTION_REV, 62, 24, HAL_RESOURCE_OUT_OF_RANGE);
  }
  SECTION("ID 63 is outside the REV PDH range") {
    int32_t status = 0;
    CHECK_FALSE(
        HAL_CheckPowerDistributionModule(63, HAL_POWER_DISTRIBUTION_REV));
    CHECK(HAL_InitializePowerDistribution(0, 63, HAL_POWER_DISTRIBUTION_REV,
                                          nullptr,
                                          &status) == HAL_INVALID_HANDLE);
    HAL_GetLastError(&status);
    CHECK(status == HAL_RESOURCE_OUT_OF_RANGE);
  }
}

TEST_CASE("Power distribution rejects unrelated CAN handles",
          "[hal][mockdata]") {
  int module = GENERATE(62, 63);
  CAPTURE(module);
  int32_t status = 0;
  auto pdh = HAL_InitializePowerDistribution(0, 62, HAL_POWER_DISTRIBUTION_REV,
                                             nullptr, &status);
  REQUIRE(status == 0);
  auto other = HAL_InitializeCAN(0, HAL_CAN_MAN_REV, module,
                                 HAL_CAN_DEV_POWER_DISTRIBUTION, &status);
  wpi::util::scope_exit cleanup{[&] {
    HAL_CleanCAN(other);
    HAL_CleanPowerDistribution(pdh);
    HALSIM_ResetPowerDistributionData(62);
  }};
  REQUIRE(status == 0);

  CHECK_FALSE(HAL_CheckPowerDistributionChannel(other, 0));
  CHECK(HAL_GetPowerDistributionVoltage(other, &status) == 0.0);
  CHECK(status == HAL_HANDLE_ERROR);
  status = 0;
  CHECK(HAL_GetPowerDistributionChannelCurrent(other, 0, &status) == 0.0);
  CHECK(status == HAL_HANDLE_ERROR);

  HAL_CleanPowerDistribution(other);
  CHECK(can::IsOpen(other));
  CHECK(HAL_CheckPowerDistributionChannel(pdh, 23));
}

TEST_CASE("Power distribution type belongs to the CAN handle",
          "[hal][mockdata]") {
  constexpr int module = 2;
  int32_t status = 0;
  auto pdp = HAL_InitializePowerDistribution(
      0, module, HAL_POWER_DISTRIBUTION_CTRE, nullptr, &status);
  REQUIRE(status == 0);
  auto pdh = HAL_InitializePowerDistribution(
      0, module, HAL_POWER_DISTRIBUTION_REV, nullptr, &status);
  wpi::util::scope_exit cleanup{[&] {
    HAL_CleanPowerDistribution(pdh);
    HAL_CleanPowerDistribution(pdp);
    HALSIM_ResetPowerDistributionData(module);
  }};
  REQUIRE(status == 0);

  CHECK(HAL_GetPowerDistributionType(pdp, &status) ==
        HAL_POWER_DISTRIBUTION_CTRE);
  CHECK(HAL_GetPowerDistributionType(pdh, &status) ==
        HAL_POWER_DISTRIBUTION_REV);
  CHECK(HAL_GetPowerDistributionNumChannels(pdp, &status) == 16);
  CHECK(HAL_GetPowerDistributionNumChannels(pdh, &status) == 24);
  CHECK_FALSE(HAL_CheckPowerDistributionChannel(pdp, 23));
  CHECK(HAL_CheckPowerDistributionChannel(pdh, 23));

  // Simulated readings are shared by numeric ID. Each handle only sees
  // channels supported by its board.
  HALSIM_SetPowerDistributionCurrent(module, 23, 4.0);
  CHECK(HAL_GetPowerDistributionTotalCurrent(pdp, &status) == 0.0);
  CHECK(HAL_GetPowerDistributionTotalCurrent(pdh, &status) == 4.0);
  CHECK(status == 0);
}

TEST_CASE("Power distribution simulation uses the board's default CAN ID",
          "[hal][mockdata]") {
  auto checkDefault = [](HAL_PowerDistributionType requested,
                         HAL_PowerDistributionType expected, int module) {
    int32_t status = 0;
    auto handle = HAL_InitializePowerDistribution(
        0, HAL_DEFAULT_POWER_DISTRIBUTION_MODULE, requested, nullptr, &status);
    REQUIRE(status == 0);
    CHECK(HAL_GetPowerDistributionType(handle, &status) == expected);
    CHECK(HAL_GetPowerDistributionModuleNumber(handle, &status) == module);
    CHECK(status == 0);
    HAL_CleanPowerDistribution(handle);
  };
  checkDefault(HAL_POWER_DISTRIBUTION_AUTOMATIC, HAL_POWER_DISTRIBUTION_CTRE,
               0);
  checkDefault(HAL_POWER_DISTRIBUTION_CTRE, HAL_POWER_DISTRIBUTION_CTRE, 0);
  checkDefault(HAL_POWER_DISTRIBUTION_REV, HAL_POWER_DISTRIBUTION_REV, 1);
}

}  // namespace wpi::hal
