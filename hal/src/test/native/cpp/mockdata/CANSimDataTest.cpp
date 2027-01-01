// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/hal/simulation/CTREPCMData.h"
#include "wpi/hal/simulation/PowerDistributionData.h"
#include "wpi/hal/simulation/REVPHData.h"

namespace {
void UnexpectedCallback(const char*, void*, const HAL_Value*) {
  FAIL("Invalid simulation index triggered a callback");
}

TEST_CASE("Direct CAN simulation access ignores invalid module IDs",
          "[hal][mockdata]") {
  int module = GENERATE(-1, 63);
  CAPTURE(module);

  HALSIM_ResetCTREPCMData(module);
  HALSIM_SetCTREPCMInitialized(module, true);
  CHECK_FALSE(HALSIM_GetCTREPCMInitialized(module));
  CHECK_FALSE(HALSIM_GetCTREPCMSolenoidOutput(module, 0));
  CHECK(HALSIM_RegisterCTREPCMInitializedCallback(module, UnexpectedCallback,
                                                  nullptr, true) == 0);
  HALSIM_CancelCTREPCMInitializedCallback(module, 1);
  HALSIM_SetCTREPCMAllSolenoids(module, 0xff);
  uint8_t solenoids = 0xff;
  HALSIM_GetCTREPCMAllSolenoids(module, &solenoids);
  CHECK(solenoids == 0);

  HALSIM_ResetREVPHData(module);
  HALSIM_SetREVPHInitialized(module, true);
  CHECK_FALSE(HALSIM_GetREVPHInitialized(module));
  CHECK_FALSE(HALSIM_GetREVPHSolenoidOutput(module, 0));
  HALSIM_RegisterREVPHAllNonSolenoidCallbacks(module, UnexpectedCallback,
                                              nullptr, true);
  HALSIM_SetREVPHAllSolenoids(module, 0xff);
  solenoids = 0xff;
  HALSIM_GetREVPHAllSolenoids(module, &solenoids);
  CHECK(solenoids == 0);

  HALSIM_ResetPowerDistributionData(module);
  HALSIM_SetPowerDistributionVoltage(module, 12.0);
  CHECK(HALSIM_GetPowerDistributionVoltage(module) == 0.0);
  CHECK(HALSIM_GetPowerDistributionCurrent(module, 0) == 0.0);
  HALSIM_RegisterPowerDistributionAllNonCurrentCallbacks(
      module, 0, UnexpectedCallback, nullptr, true);
  double currents[] = {1.0, 2.0};
  HALSIM_SetPowerDistributionAllCurrents(module, currents, 1);
  HALSIM_GetPowerDistributionAllCurrents(module, currents, 1);
  CHECK(currents[0] == 0.0);
  CHECK(currents[1] == 2.0);
}

TEST_CASE("Direct CAN simulation access checks each device's channel count",
          "[hal][mockdata]") {
  constexpr int module = 62;
  SECTION("CTRE PCM") {
    int channel = GENERATE(-1, 8);
    CAPTURE(channel);
    HALSIM_SetCTREPCMSolenoidOutput(module, 7, true);
    HALSIM_SetCTREPCMSolenoidOutput(module, channel, true);
    CHECK_FALSE(HALSIM_GetCTREPCMSolenoidOutput(module, channel));
    CHECK(HALSIM_GetCTREPCMSolenoidOutput(module, 7));
    HALSIM_RegisterCTREPCMAllSolenoidCallbacks(
        module, channel, UnexpectedCallback, nullptr, true);
    HALSIM_ResetCTREPCMData(module);
  }
  SECTION("REV PH") {
    int channel = GENERATE(-1, 16);
    CAPTURE(channel);
    HALSIM_SetREVPHSolenoidOutput(module, 15, true);
    HALSIM_SetREVPHSolenoidOutput(module, channel, true);
    CHECK_FALSE(HALSIM_GetREVPHSolenoidOutput(module, channel));
    CHECK(HALSIM_GetREVPHSolenoidOutput(module, 15));
    CHECK(HALSIM_RegisterREVPHSolenoidOutputCallback(
              module, channel, UnexpectedCallback, nullptr, true) == 0);
    HALSIM_CancelREVPHSolenoidOutputCallback(module, channel, 1);
    HALSIM_ResetREVPHData(module);
  }
  SECTION("Power distribution") {
    int channel = GENERATE(-1, 24);
    CAPTURE(channel);
    HALSIM_SetPowerDistributionCurrent(module, 23, 2.0);
    HALSIM_SetPowerDistributionCurrent(module, channel, 5.0);
    CHECK(HALSIM_GetPowerDistributionCurrent(module, channel) == 0.0);
    CHECK(HALSIM_GetPowerDistributionCurrent(module, 23) == 2.0);
    CHECK(HALSIM_RegisterPowerDistributionCurrentCallback(
              module, channel, UnexpectedCallback, nullptr, true) == 0);
    HALSIM_ResetPowerDistributionData(module);
  }
}
}  // namespace
