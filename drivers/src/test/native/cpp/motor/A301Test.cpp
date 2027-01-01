// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/motor/A301.hpp"

#include <chrono>
#include <semaphore>
#include <thread>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/hal/CAN.h"
#include "wpi/hal/Errors.h"
#include "wpi/hal/simulation/CanData.h"
#include "wpi/hal/simulation/MockHooks.h"
#include "wpi/util/scope"
#include "wpi/util/string.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi;

TEST_CASE("A301 high-level API", "[drivers][a301]") {
  A301 a301{CANPort::CAN_S0, 31};
  CHECK(a301.GetBusId() == 0);
  CHECK(a301.GetDeviceId() == 31);
  CHECK_FALSE(a301.IsConnected());

  a301.SetThrottle(0.25);
  CHECK(a301.GetThrottle() == Catch::Approx(0.25));
  a301.SetVoltage(wpi::units::volt_t{6.0});
  CHECK(a301.GetThrottle() == Catch::Approx(0.5));

  CHECK(a301.SetVelocity(125.0) == A301Error::SUCCESS);
  CHECK(a301.SetRelativePosition(3.0) == A301Error::SUCCESS);
  CHECK(a301.SetRelativePositionWithSpeed(3.0, 50.0) == A301Error::SUCCESS);
  CHECK(a301.SetAbsolutePosition(0.25) == A301Error::SUCCESS);
  CHECK(a301.SetAbsolutePositionWithSpeed(0.25, 50.0) == A301Error::SUCCESS);
  CHECK(a301.SetCurrent(10.0) == A301Error::SUCCESS);
  CHECK(a301.SetRelativeEncoderPosition(2.0) == A301Error::SUCCESS);
  CHECK(a301.SetAbsoluteEncoderPosition(0.1) == A301Error::SUCCESS);
  CHECK(a301.SetIdleMode(A301::IdleMode::BRAKE) == A301Error::SUCCESS);
  CHECK(a301.EnableAbsolutePositionContinuousInput() == A301Error::SUCCESS);
  CHECK(a301.DisableAbsolutePositionContinuousInput() == A301Error::SUCCESS);
  CHECK(a301.ClearFaults() == A301Error::SUCCESS);

  a301.SetInverted(true);
  CHECK(a301.GetInverted());
  auto callback = HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void*, int32_t, uint32_t messageId,
         HAL_CANReceiveMessage* message, int32_t* status) {
        if (messageId == (0x0203b840u | 31)) {
          message->timeStamp = wpi::util::Now();
          message->message.dataSize = 8;
          *status = 0;
        }
      },
      nullptr);
  CHECK(a301.IsConnected());
  CHECK_FALSE(a301.GetBusVoltage().IsValid());
  HALSIM_CancelCanReceiveMessageCallback(callback);
  CHECK(a301.SetAbsoluteEncoderRangeOffset(0.25) == A301Error::SUCCESS);
  CHECK(a301.SetAbsoluteEncoderRangeOffset(0.75) == A301Error::PARAM_INVALID);

  auto voltage = a301.GetBusVoltage();
  CHECK_FALSE(voltage.IsValid());
  CHECK(voltage.GetError() == A301Error::TIMEOUT);

  a301.StopMotor();
  CHECK(a301.GetThrottle() == Catch::Approx(0.0));
  CHECK(a301.ResetSafeParameters() == A301Error::SUCCESS);
  CHECK(a301.CompleteFactoryReset() == A301Error::SUCCESS);
}

TEST_CASE("A301 disabling Status 2 invalidates the cached encoder signal",
          "[drivers][a301]") {
  A301 motor{CANPort::CAN_S0, 31};
  auto callback = HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void*, int32_t, uint32_t id,
         HAL_CANReceiveMessage* message, int32_t*) {
        if (id == (0x0203b880u | 31)) {
          message->timeStamp = wpi::util::Now();
          message->message.dataSize = 8;
          // Little-endian float, 125 RPM.
          message->message.data[2] = 0xfa;
          message->message.data[3] = 0x42;
        }
      },
      nullptr);
  auto sample = motor.GetEncoderVelocity();
  HALSIM_CancelCanReceiveMessageCallback(callback);
  REQUIRE(sample.IsValid());
  REQUIRE(sample.Get() == 125.0);

  motor.EncoderVelocityPeriodMs(0);
  CHECK_FALSE(motor.IsConnected());
  auto disabled = motor.GetEncoderVelocity();
  CHECK_FALSE(disabled.IsValid());
  CHECK(disabled.GetError() == A301Error::TIMEOUT);
  CHECK(disabled.Get(-1.0) == -1.0);
  CHECK(disabled.Get() == sample.Get());
  CHECK(disabled.GetTimestamp() == sample.GetTimestamp());

  SECTION("re-enable") {
    motor.EncoderVelocityPeriodMs(20);
  }
  SECTION("reset") {
    REQUIRE(motor.ResetSafeParameters() == A301Error::SUCCESS);
  }
  CHECK_FALSE(motor.IsConnected());
  auto waiting = motor.GetEncoderVelocity();
  CHECK_FALSE(waiting.IsValid());
  CHECK(waiting.GetError() == A301Error::TIMEOUT);
  CHECK(waiting.Get() == sample.Get());
  CHECK(waiting.GetTimestamp() == sample.GetTimestamp());
}

TEST_CASE("A301 reports the gearbox from Status 0", "[drivers][a301]") {
  A301 motor{CANPort::CAN_S0, 31};
  int id = GENERATE(0, 1, 2, 3, 4, 15);
  auto callback = HALSIM_RegisterCanReceiveMessageCallback(
      [](const char*, void* param, int32_t, uint32_t messageId,
         HAL_CANReceiveMessage* message, int32_t*) {
        if (messageId == (0x0203b800u | 31)) {
          message->timeStamp = wpi::util::Now();
          message->message.dataSize = 8;
          message->message.data[6] = *static_cast<int*>(param) << 1;
        }
      },
      &id);
  wpi::util::scope_exit cancel{
      [&] { HALSIM_CancelCanReceiveMessageCallback(callback); }};
  auto gearbox = motor.GetGearboxRPM();
  REQUIRE(gearbox.IsValid());
  using RPM = A301::GearboxRPM;
  constexpr RPM speeds[]{RPM::UNKNOWN, RPM::RPM_200, RPM::RPM_500,
                         RPM::RPM_1500, RPM::RPM_5000};
  CHECK(gearbox.Get() == (id <= 4 ? speeds[id] : RPM::UNKNOWN));
}

TEST_CASE("A301 warns on initial zero failures and accepts later commands",
          "[drivers][a301]") {
  int32_t failure =
      GENERATE(HAL_INCOMPATIBLE_STATE, HAL_ERR_CANSessionMux_NotInitialized,
               HAL_WARN_CANSessionMux_TxQueueFull,
               HAL_WARN_CANSessionMux_SocketBufferFull);
  CAPTURE(failure);
  static std::vector<int32_t> warnings;
  warnings.clear();
  HALSIM_SetSendError([](HAL_Bool isError, int32_t code,
                         const WPI_String* details, const WPI_String*,
                         const WPI_String*, HAL_Bool) {
    CHECK_FALSE(isError);
    auto message = wpi::util::to_string_view(details);
    CHECK(message.contains("A301 bus 0 device 31"));
    CHECK_FALSE(message.contains("Unknown error status"));
    warnings.push_back(code);
    return 0;
  });
  wpi::util::scope_exit restore{[] { HALSIM_SetSendError(nullptr); }};
  auto callback = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t* status) {
        if (periodMs > 0) {
          *status = *static_cast<int32_t*>(param);
        }
      },
      &failure);
  wpi::util::scope_exit cancel{
      [&] { HALSIM_CancelCanSendMessageCallback(callback); }};
  A301 motor{CANPort::CAN_S0, 31};
  CHECK(warnings == std::vector<int32_t>{failure});
  failure = 0;
  motor.SetThrottle(0.25);
  CHECK(motor.GetThrottle() == 0.25);
  CHECK(warnings.size() == 1);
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
  CHECK(result == A301Error::CAN_DISCONNECTED);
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

TEST_CASE("A301 independent writes complete during a send callback",
          "[drivers][a301]") {
  A301 source{CANPort::CAN_S0, 31};
  A301 other{CANPort::CAN_S1, 30};
  bool sameController = GENERATE(true, false);
  CAPTURE(sameController);
  struct State {
    A301& target;
    std::binary_semaphore start{0};
    std::binary_semaphore finished{0};
    bool finishedDuringCallback = false;
    double nestedThrottle = 0;
    int sends = 0;
  } state{sameController ? source : other};
  auto callback = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t id, const HAL_CANMessage*,
         int32_t periodMs, int32_t*) {
        auto& state = *static_cast<State*>(param);
        if (periodMs > 0) {
          ++state.sends;
        }
        if (id != (0x02035c40u | 31)) {
          return;
        }
        state.start.release();
        state.finishedDuringCallback =
            state.finished.try_acquire_for(std::chrono::seconds{2});
        if (!state.finishedDuringCallback) {
          return;
        }
        state.target.SetThrottle(0.25);
        state.nestedThrottle = state.target.GetThrottle();
      },
      &state);
  std::thread writer{[&] {
    if (state.start.try_acquire_for(std::chrono::seconds{2})) {
      state.target.SetThrottle(0.75);
      state.finished.release();
    }
  }};
  source.SetInverted(true);
  writer.join();
  HALSIM_CancelCanSendMessageCallback(callback);

  CHECK(state.finishedDuringCallback);
  CHECK(state.sends == 2);
  CHECK(state.nestedThrottle == 0.25);
  CHECK(state.target.GetThrottle() == 0.25);
}

TEST_CASE("A301 stop warnings cannot commit an unsent throttle",
          "[drivers][a301]") {
  A301 motor{CANPort::CAN_S0, 31};
  motor.SetThrottle(0.25);
  REQUIRE(motor.SetVelocity(125.0) == A301Error::SUCCESS);
  struct State {
    int32_t warning;
    int stops = 0;
    int starts = 0;
  } state{GENERATE(HAL_WARN_CANSessionMux_TxQueueFull,
                   HAL_WARN_CANSessionMux_SocketBufferFull)};
  CAPTURE(state.warning);
  HALSIM_SetSendError([](HAL_Bool, int32_t, const WPI_String*,
                         const WPI_String*, const WPI_String*,
                         HAL_Bool) { return 0; });
  auto callback = HALSIM_RegisterCanSendMessageCallback(
      [](const char*, void* param, int32_t, uint32_t, const HAL_CANMessage*,
         int32_t periodMs, int32_t* status) {
        auto& state = *static_cast<State*>(param);
        if (periodMs == HAL_CAN_SEND_PERIOD_STOP_REPEATING) {
          ++state.stops;
          *status = state.warning;
        } else if (periodMs > 0) {
          ++state.starts;
        }
      },
      &state);
  motor.SetThrottle(0.75);
  HALSIM_CancelCanSendMessageCallback(callback);
  HALSIM_SetSendError(nullptr);

  CHECK(state.stops == 1);
  CHECK(state.starts == 0);
  CHECK(motor.GetThrottle() == 0.25);
  motor.SetVoltage(wpi::units::volt_t{6.0});
  CHECK(motor.GetThrottle() == 0.5);
}

TEST_CASE("A301 status signal maps HAL errors", "[drivers][a301]") {
  A301StatusSignal<int> rejected{0, HAL_INCOMPATIBLE_STATE, 300};
  CHECK(rejected.GetError() == A301Error::GENERAL_ERROR);

  A301StatusSignal<int> valid{4, 0, 301};
  CHECK(valid.IsValid());
  CHECK(valid.GetError() == A301Error::SUCCESS);
  CHECK(valid.Get() == 4);
  CHECK(valid.Get(8) == 4);
  CHECK(valid.GetTimestamp() == 301);
  CHECK(valid.GetStatus() == 0);
  CHECK(valid.Map([](int value) { return value * 2; }).Get() == 8);

  A301StatusSignal<int> timeout{4, HAL_CAN_TIMEOUT, 302};
  CHECK_FALSE(timeout.IsValid());
  CHECK(timeout.Get(8) == 8);
  CHECK(timeout.GetError() == A301Error::TIMEOUT);
}
