// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/motor/A301.hpp"

#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/hal/CAN.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/simulation/CanData.h"
#include "wpi/hal/simulation/MockHooks.h"

using namespace wpi;

TEST_CASE("A301 high-level API", "[drivers][a301]") {
  A301 a301{CANPort::CAN_S0, 31};
  CHECK(a301.GetBusId() == 0);
  CHECK(a301.GetDeviceId() == 31);

  a301.SetThrottle(0.25);
  CHECK(a301.GetThrottle() == Catch::Approx(0.25));
  a301.SetVoltage(wpi::units::volt_t{6.0});
  CHECK(a301.GetThrottle() == Catch::Approx(0.5));

  CHECK(a301.SetVelocity(125.0) == A301Error::kOk);
  CHECK(a301.SetRelativePosition(3.0) == A301Error::kOk);
  CHECK(a301.SetRelativePositionWithSpeed(3.0, 50.0) == A301Error::kOk);
  CHECK(a301.SetAbsolutePosition(0.25) == A301Error::kOk);
  CHECK(a301.SetAbsolutePositionWithSpeed(0.25, 50.0) == A301Error::kOk);
  CHECK(a301.SetCurrent(10.0) == A301Error::kOk);
  CHECK(a301.SetRelativeEncoderPosition(2.0) == A301Error::kOk);
  CHECK(a301.SetAbsoluteEncoderPosition(0.1) == A301Error::kOk);
  CHECK(a301.SetIdleMode(A301::IdleMode::kBrake) == A301Error::kOk);
  CHECK(a301.EnableAbsolutePositionContinuousInput() == A301Error::kOk);
  CHECK(a301.DisableAbsolutePositionContinuousInput() == A301Error::kOk);
  CHECK(a301.ClearFaults() == A301Error::kOk);

  a301.SetInverted(true);
  bool requested = false;
  auto sendCallback = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t messageId,
         const HAL_CANMessage*, int32_t, int32_t*) {
        if (messageId == (0x02035440u | 31)) {
          *static_cast<bool*>(param) = true;
        }
      },
      &requested);
  auto callback = HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t messageId,
         HAL_CANReceiveMessage* message, int32_t* status) {
        if (messageId == (0x02035040u | 31) && *static_cast<bool*>(param)) {
          *static_cast<bool*>(param) = false;
          message->message.dataSize = 1;
          message->message.data[0] = 1;
          *status = 0;
        }
      },
      &requested);
  CHECK(a301.GetInverted());
  HALSIM_CancelCanReceiveMessageCallback(callback);
  HALSIM_CancelCanSendMessageCallback(sendCallback);
  CHECK(a301.SetAbsoluteEncoderRangeOffset(0.25) == A301Error::kOk);
  CHECK(a301.SetAbsoluteEncoderRangeOffset(0.75) == A301Error::kParamInvalid);

  auto voltage = a301.GetBusVoltage();
  CHECK_FALSE(voltage.IsValid());
  CHECK(voltage.GetError() == A301Error::kTimeout);

  a301.SetThrottle(0.0);
  CHECK(a301.GetThrottle() == Catch::Approx(0.0));
}

TEST_CASE("A301 reports failed commands that have no error return",
          "[drivers][a301]") {
  A301 motor{CANPort::CAN_S0, 31};
  static std::vector<int32_t> errors;
  errors.clear();
  HALSIM_SetSendError([](HAL_Bool, int32_t code, const WPI_String*,
                         const WPI_String*, const WPI_String*, HAL_Bool) {
    errors.push_back(code);
    return 0;
  });
  auto callback = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void*, int32_t, uint32_t, const HAL_CANMessage*, int32_t,
         int32_t* status) { *status = HAL_CAN_BUFFER_OVERRUN; },
      nullptr);
  motor.SetThrottle(0.25);
  motor.SetVoltage(wpi::units::volt_t{6.0});
  motor.SetInverted(true);
  motor.FaultsPeriodMs(-1);
  auto result = motor.SetVelocity(12.0);
  HALSIM_CancelCanSendMessageCallback(callback);
  HALSIM_SetSendError(nullptr);

  CHECK(motor.GetThrottle() == 0.0);
  CHECK(result == A301Error::kCANDisconnected);
  CHECK(errors == std::vector<int32_t>{
                      HAL_CAN_BUFFER_OVERRUN, HAL_CAN_BUFFER_OVERRUN,
                      HAL_CAN_BUFFER_OVERRUN, HAL_PARAMETER_OUT_OF_RANGE});
}

TEST_CASE("A301 caches only accepted throttle and voltage commands",
          "[drivers][a301]") {
  A301 motor{CANPort::CAN_S0, 31};
  struct State {
    A301& motor;
    int sends = 0;
    double afterRejection = 0.0;
  } state{motor};
  HALSIM_SetSendError([](HAL_Bool, int32_t, const WPI_String*,
                         const WPI_String*, const WPI_String*,
                         HAL_Bool) { return 0; });
  auto callback = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t* status) {
        if (periodMs <= 0) {
          return;
        }
        auto& state = *static_cast<State*>(param);
        if (++state.sends == 1) {
          state.motor.SetThrottle(0.75);
          state.afterRejection = state.motor.GetThrottle();
        } else {
          *status = HAL_WARN_CANSessionMux_TxQueueFull;
        }
      },
      &state);
  motor.SetThrottle(0.25);
  auto throttle = motor.GetThrottle();
  motor.SetVoltage(wpi::units::volt_t{6.0});
  HALSIM_CancelCanSendMessageCallback(callback);
  HALSIM_SetSendError(nullptr);

  CHECK(state.sends == 2);
  CHECK(state.afterRejection == 0.0);
  CHECK(throttle == 0.25);
  CHECK(motor.GetThrottle() == 0.5);
}

TEST_CASE("A301 status signal maps HAL errors", "[drivers][a301]") {
  A301StatusSignal<int> valid{4, 0, 301};
  CHECK(valid.IsValid());
  CHECK(valid.Get() == 4);
  CHECK(valid.Get(8) == 4);
  CHECK(valid.GetTimestamp() == 301);
  CHECK(valid.GetStatus() == 0);
  CHECK(valid.Map([](int value) { return value * 2; }).Get() == 8);

  A301StatusSignal<int> timeout{4, HAL_CAN_TIMEOUT, 302};
  CHECK_FALSE(timeout.IsValid());
  CHECK(timeout.Get(8) == 8);
  CHECK(timeout.GetError() == A301Error::kTimeout);
}
