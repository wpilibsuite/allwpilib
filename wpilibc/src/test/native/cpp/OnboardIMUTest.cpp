// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/imu/OnboardIMU.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <numbers>
#include <variant>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "callback_helpers/TestCallbackHelpers.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/IMU.h"
#include "wpi/simulation/OnboardIMUSim.hpp"
#include "wpi/telemetry/MockTelemetryBackend.hpp"
#include "wpi/telemetry/Telemetry.hpp"
#include "wpi/telemetry/TelemetryRegistry.hpp"

using namespace wpi;

TEST_CASE("OnboardIMUTest SimDevices", "[wpilibc]") {
  OnboardIMU imu{OnboardIMU::FLAT};

  CHECK(0.0 == imu.GetAngleX().value());
  CHECK(0.0 == imu.GetAngleY().value());
  CHECK(0.0 == imu.GetAngleZ().value());

  CHECK(0.0 == imu.GetGyroRateX().value());
  CHECK(0.0 == imu.GetGyroRateY().value());
  CHECK(0.0 == imu.GetGyroRateZ().value());

  CHECK(0.0 == imu.GetAccelX().value());
  CHECK(0.0 == imu.GetAccelY().value());
  CHECK(0.0 == imu.GetAccelZ().value());

  CHECK(0.0 == imu.GetYaw().value());

  sim::OnboardIMUSim sim{};

  sim.SetAngleX(wpi::units::radian_t{1});
  sim.SetAngleY(wpi::units::radian_t{2});
  sim.SetAngleZ(wpi::units::radian_t{3});

  sim.SetGyroRateX(wpi::units::radians_per_second_t{3.504});
  sim.SetGyroRateY(wpi::units::radians_per_second_t{1.91});
  sim.SetGyroRateZ(wpi::units::radians_per_second_t{22.9});

  sim.SetAccelX(wpi::units::meters_per_second_squared_t{-1});
  sim.SetAccelY(wpi::units::meters_per_second_squared_t{-2});
  sim.SetAccelZ(wpi::units::meters_per_second_squared_t{-3});

  sim.SetYaw(wpi::units::radian_t{1.234});

  CHECK(1.0 == imu.GetAngleX().value());
  CHECK(2.0 == imu.GetAngleY().value());
  CHECK(3.0 == imu.GetAngleZ().value());

  CHECK(3.504 == imu.GetGyroRateX().value());
  CHECK(1.91 == imu.GetGyroRateY().value());
  CHECK(22.9 == imu.GetGyroRateZ().value());

  CHECK(-1.0 == imu.GetAccelX().value());
  CHECK(-2.0 == imu.GetAccelY().value());
  CHECK(-3.0 == imu.GetAccelZ().value());

  CHECK(1.234 == imu.GetYaw().value());
}

TEST_CASE("OnboardIMUTest SetYawTrim", "[wpilibc]") {
  OnboardIMU imu{OnboardIMU::FLAT};
  sim::OnboardIMUSim sim{};
  sim.SetYawTrim(wpi::units::radian_t{0.0});

  sim::DoubleCallback callback;
  auto cb = sim.RegisterYawTrimCallback(callback.GetCallback(), false);

  imu.SetYawTrim(wpi::units::radian_t{0.05});
  CHECK(callback.WasTriggered());
  CHECK(0.05 == callback.GetLastValue());
  CHECK(0.05 == sim.GetYawTrim().value());

  int32_t status = 0;
  HAL_SetIMUYawTrim(std::numeric_limits<double>::quiet_NaN(), &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  CHECK(0.05 == sim.GetYawTrim().value());

  status = 0;
  HAL_SetIMUYawTrim(std::numeric_limits<double>::infinity(), &status);
  CHECK(status == HAL_PARAMETER_OUT_OF_RANGE);
  CHECK(0.05 == sim.GetYawTrim().value());
}

TEST_CASE("OnboardIMUTest Telemetry", "[wpilibc]") {
  using wpi::telemetry::MockTelemetryBackend;

  wpi::telemetry::TelemetryRegistry::Reset();
  auto mock = std::make_shared<MockTelemetryBackend>();
  wpi::telemetry::TelemetryRegistry::RegisterBackend("", mock);

  OnboardIMU imu{OnboardIMU::FLAT};
  sim::OnboardIMUSim sim{};
  sim.SetYaw(wpi::units::radian_t{0.5});
  imu.ResetYaw();
  sim.SetYaw(wpi::units::radian_t{0.5 + std::numbers::pi / 2});

  wpi::telemetry::Log("imu", imu);

  auto type =
      mock->GetLastValue<MockTelemetryBackend::LogStringValue>("/imu/.type");
  auto value = mock->GetLastValue<double>("/imu/Value");
  auto actions = mock->GetActions();

  // Resetting the registry also clears the mock's last values
  sim.SetYaw(wpi::units::radian_t{0.0});
  wpi::telemetry::TelemetryRegistry::Reset();

  REQUIRE(type);
  CHECK(type->value == "Gyro");
  REQUIRE(value);
  CHECK_THAT(*value, Catch::Matchers::WithinAbs(90.0, 1e-9));
  CHECK(std::any_of(actions.begin(), actions.end(), [](const auto& action) {
    auto* property =
        std::get_if<MockTelemetryBackend::SetPropertyValue>(&action.value);
    return action.path == "/imu/Value" && property && property->key == "unit" &&
           property->value == "\"deg\"";
  }));
}
