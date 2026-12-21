// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/DCMotorSim.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "motorcontrol/TestPWMMotorController.hpp"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"
#include "wpi/math/controller/PIDController.hpp"
#include "wpi/math/system/Models.hpp"
#include "wpi/simulation/BatterySim.hpp"
#include "wpi/simulation/QuadratureEncoderSim.hpp"
#include "wpi/simulation/SystemcoreSim.hpp"
#include "wpi/system/RobotController.hpp"

TEST_CASE("DCMotorSimTest VoltageSteadyState", "[wpilibc][simulation]") {
  wpi::math::DCMotor gearbox = wpi::math::DCMotor::Neo(1);
  auto plant = wpi::math::Models::AngularPositionFromPhysicalConstants(
      wpi::math::DCMotor::Neo(1), wpi::units::kilogram_square_meter_t{0.0005},
      1.0);
  wpi::sim::DCMotorSim sim{plant, gearbox};

  wpi::QuadratureEncoder encoder{0, 1};
  wpi::sim::QuadratureEncoderSim encoderSim{encoder};
  wpi::TestPWMMotorController motor{0};

  wpi::sim::SystemcoreSim::ResetData();
  encoderSim.ResetData();

  // Spin-up
  for (int i = 0; i < 100; i++) {
    // RobotPeriodic runs first
    motor.SetVoltage(12_V);

    // Then, SimulationPeriodic runs
    wpi::sim::SystemcoreSim::SetVInVoltage(
        wpi::sim::BatterySim::Calculate({sim.GetSupplyCurrent()}));
    sim.SetInputVoltage(motor.GetThrottle() *
                        wpi::RobotController::GetBatteryVoltage());
    sim.Update(20_ms);
    encoderSim.SetRate(sim.GetAngularVelocity().value());
  }

  CHECK_THAT((gearbox.Kv * 12_V).value(),
             Catch::Matchers::WithinAbs(encoder.GetRate(), 0.1));

  // Decay
  for (int i = 0; i < 100; i++) {
    // RobotPeriodic runs first
    motor.SetVoltage(0_V);

    // Then, SimulationPeriodic runs
    wpi::sim::SystemcoreSim::SetVInVoltage(
        wpi::sim::BatterySim::Calculate({sim.GetSupplyCurrent()}));
    sim.SetInputVoltage(motor.GetThrottle() *
                        wpi::RobotController::GetBatteryVoltage());
    sim.Update(20_ms);
    encoderSim.SetRate(sim.GetAngularVelocity().value());
  }

  CHECK_THAT(0, Catch::Matchers::WithinAbs(encoder.GetRate(), 0.1));
}

TEST_CASE("DCMotorSimTest PositionFeedbackControl", "[wpilibc][simulation]") {
  wpi::math::DCMotor gearbox = wpi::math::DCMotor::Neo(1);
  auto plant = wpi::math::Models::AngularPositionFromPhysicalConstants(
      wpi::math::DCMotor::Neo(1), wpi::units::kilogram_square_meter_t{0.0005},
      1.0);
  wpi::sim::DCMotorSim sim{plant, gearbox};

  wpi::math::PIDController controller{0.04, 0.0, 0.001};

  wpi::QuadratureEncoder encoder{0, 1};
  wpi::sim::QuadratureEncoderSim encoderSim{encoder};
  wpi::TestPWMMotorController motor{0};

  wpi::sim::SystemcoreSim::ResetData();
  encoderSim.ResetData();

  for (int i = 0; i < 140; i++) {
    // RobotPeriodic runs first
    motor.SetThrottle(controller.Calculate(encoder.GetDistance(), 750));

    // Then, SimulationPeriodic runs
    wpi::sim::SystemcoreSim::SetVInVoltage(
        wpi::sim::BatterySim::Calculate({sim.GetSupplyCurrent()}));
    sim.SetInputVoltage(motor.GetThrottle() *
                        wpi::RobotController::GetBatteryVoltage());
    sim.Update(20_ms);
    encoderSim.SetDistance(sim.GetAngularPosition().value());
    encoderSim.SetRate(sim.GetAngularVelocity().value());
  }

  CHECK_THAT(encoder.GetDistance(), Catch::Matchers::WithinAbs(750, 1.0));
  CHECK_THAT(encoder.GetRate(), Catch::Matchers::WithinAbs(0, 0.1));
}
