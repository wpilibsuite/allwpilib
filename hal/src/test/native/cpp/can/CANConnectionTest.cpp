// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <stdint.h>

#include <initializer_list>

#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/CANAPI.h"
#include "wpi/hal/CTREPCM.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/HAL.h"
#include "wpi/hal/PowerDistribution.h"
#include "wpi/hal/REVPH.h"
#include "wpi/hal/simulation/CanData.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/util/scope"
#include "wpi/util/timestamp.hpp"

namespace {

struct Frame {
  uint32_t id = 0;
  uint8_t size = 8;
  uint8_t data = 0;
};

int32_t RegisterReceive(Frame& frame) {
  return HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t bus, uint32_t id,
         HAL_CANReceiveMessage* message, int32_t*) {
        auto& next = *static_cast<Frame*>(param);
        if (bus == 1 && id == next.id) {
          message->timeStamp = wpi::util::Now();
          message->message.dataSize = next.size;
          message->message.data[0] = next.data;
          next.id = 0;
        }
      },
      &frame);
}

void CheckConnection(HAL_Handle handle,
                     HAL_Bool (*connected)(HAL_Handle, int32_t*),
                     void (*close)(HAL_Handle),
                     std::initializer_list<uint32_t> statusIds,
                     int64_t timeoutNs) {
  REQUIRE(handle != HAL_INVALID_HANDLE);
  wpi::util::scope_exit cleanup{[&] {
    if (handle != HAL_INVALID_HANDLE) {
      close(handle);
    }
  }};
  int32_t status = 0;
  Frame frame;
  auto receive = RegisterReceive(frame);
  int sends = 0;
  auto send = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t, int32_t*) { ++*static_cast<int*>(param); },
      &sends);
  HALSIM_PauseTiming();
  wpi::util::scope_exit restore{[&] {
    HALSIM_ResumeTiming();
    HALSIM_CancelCanReceiveMessageCallback(receive);
    HALSIM_CancelCanSendMessageCallback(send);
  }};

  CHECK_FALSE(connected(handle, &status));
  CHECK(status == 0);
  for (uint32_t id : statusIds) {
    CAPTURE(id);
    frame = {id, 4};
    CHECK_FALSE(connected(handle, &status));
    CHECK(status == 0);
    frame = {id, 8};
    REQUIRE(connected(handle, &status));
    CHECK(status == 0);
    CHECK(frame.id == 0);
    HALSIM_StepTiming(timeoutNs);
    CHECK(connected(handle, &status));
    HALSIM_StepTiming(1);
    CHECK_FALSE(connected(handle, &status));
    CHECK(status == 0);
  }
  CHECK(sends == 0);

  frame = {*statusIds.begin(), 8};
  REQUIRE(connected(handle, &status));
  close(handle);
  CHECK_FALSE(connected(handle, &status));
  CHECK(status == HAL_HANDLE_ERROR);
  handle = HAL_INVALID_HANDLE;
}

}  // namespace

TEST_CASE("A short PDH status frame cannot replace cached telemetry",
          "[hal][can]") {
  HAL_Initialize();
  int32_t status = 0;
  auto handle = HAL_InitializePowerDistribution(
      1, 1, HAL_POWER_DISTRIBUTION_REV, nullptr, &status);
  REQUIRE(status == 0);
  Frame frame{0x08051801, 8, 10};
  auto receive = RegisterReceive(frame);
  HALSIM_PauseTiming();
  wpi::util::scope_exit cleanup{[&] {
    HALSIM_ResumeTiming();
    HALSIM_CancelCanReceiveMessageCallback(receive);
    HAL_CleanPowerDistribution(handle);
  }};

  REQUIRE(HAL_IsPowerDistributionConnected(handle, &status));
  // A previous channel error must not hide a fresh cached status frame.
  HAL_GetPowerDistributionChannelCurrent(handle, 24, &status);
  REQUIRE(status == HAL_RESOURCE_OUT_OF_RANGE);
  CHECK(HAL_IsPowerDistributionConnected(handle, &status));
  CHECK(status == 0);

  HALSIM_StepTiming(1'000'000);
  frame = {0x08051801, 4, 21};
  CHECK_FALSE(HAL_IsPowerDistributionConnected(handle, &status));
  CHECK(status == 0);
  REQUIRE(frame.id == 0);

  // Simulated PDH handles are CAN handles. Read the same cache as Systemcore.
  HAL_CANReceiveMessage cached{};
  HAL_ReadCANPacketTimeout(handle, 0x60, &cached, 40, &status);
  REQUIRE(status == 0);
  CHECK(cached.message.dataSize == 8);
  CHECK(cached.message.data[0] == 10);
  HALSIM_StepTiming(1'000'000);
  CHECK(HAL_IsPowerDistributionConnected(handle, &status));
  HALSIM_StepTiming(38'000'001);
  CHECK_FALSE(HAL_IsPowerDistributionConnected(handle, &status));
}

TEST_CASE("Power distribution connection checks reject unrelated CAN handles",
          "[hal][can]") {
  HAL_Initialize();
  int32_t status = 0;
  auto owner = HAL_InitializePowerDistribution(1, 1, HAL_POWER_DISTRIBUTION_REV,
                                               nullptr, &status);
  REQUIRE(status == 0);
  wpi::util::scope_exit cleanup{[&] { HAL_CleanPowerDistribution(owner); }};

  for (auto type : {HAL_CAN_DEV_PNEUMATICS, HAL_CAN_DEV_POWER_DISTRIBUTION}) {
    CAPTURE(type);
    auto raw = HAL_InitializeCAN(1, HAL_CAN_MAN_REV, 1, type, &status);
    REQUIRE(status == 0);
    Frame frame{type == HAL_CAN_DEV_PNEUMATICS ? 0x09051801u : 0x08051801u};
    auto receive = RegisterReceive(frame);
    wpi::util::scope_exit restore{[&] {
      HALSIM_CancelCanReceiveMessageCallback(receive);
      HAL_CleanCAN(raw);
    }};
    CHECK_FALSE(HAL_IsPowerDistributionConnected(raw, &status));
    CHECK(status == HAL_HANDLE_ERROR);
    HAL_CleanPowerDistribution(raw);
    // The raw handle and its unread frame must both still be available.
    status = 0;
    HAL_CANReceiveMessage message{};
    HAL_ReadCANPacketNew(raw, 0x60, &message, &status);
    CHECK(status == 0);
    CHECK(message.message.dataSize == 8);
  }
}

TEST_CASE("CAN devices report fresh periodic status frames", "[hal][can]") {
  HAL_Initialize();
  int32_t status = 0;
  SECTION("CTRE PCM") {
    auto handle = HAL_InitializeCTREPCM(1, 1, nullptr, &status);
    REQUIRE(status == 0);
    CheckConnection(handle, HAL_IsCTREPCMConnected, HAL_FreeCTREPCM,
                    {0x09041401, 0x09041441}, 100'000'000);
  }
  SECTION("REV PH") {
    auto handle = HAL_InitializeREVPH(1, 1, nullptr, &status);
    REQUIRE(status == 0);
    CheckConnection(handle, HAL_IsREVPHConnected, HAL_FreeREVPH,
                    {0x09051801, 0x09051841}, 100'000'000);
  }
  SECTION("CTRE PDP") {
    auto handle = HAL_InitializePowerDistribution(
        1, 1, HAL_POWER_DISTRIBUTION_CTRE, nullptr, &status);
    REQUIRE(status == 0);
    CheckConnection(
        handle, HAL_IsPowerDistributionConnected, HAL_CleanPowerDistribution,
        {0x08041401, 0x08041441, 0x08041481, 0x08041741}, 100'000'000);
  }
  SECTION("REV PDH") {
    auto handle = HAL_InitializePowerDistribution(
        1, 1, HAL_POWER_DISTRIBUTION_REV, nullptr, &status);
    REQUIRE(status == 0);
    CheckConnection(
        handle, HAL_IsPowerDistributionConnected, HAL_CleanPowerDistribution,
        {0x08051801, 0x08051841, 0x08051881, 0x080518c1, 0x08051901},
        40'000'000);
  }
}
