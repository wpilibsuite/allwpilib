// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "motorcontrol/TestPWMMotorController.hpp"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"
#include "wpi/math/controller/PIDController.hpp"
#include "wpi/math/controller/SimpleMotorFeedforward.hpp"
#include "wpi/math/system/Models.hpp"
#include "wpi/simulation/BatterySim.hpp"
#include "wpi/simulation/FlywheelSim.hpp"
#include "wpi/simulation/QuadratureEncoderSim.hpp"
#include "wpi/simulation/SystemcoreSim.hpp"
#include "wpi/system/RobotController.hpp"
#include "wpi/units/angular_acceleration.hpp"
#include "wpi/units/angular_velocity.hpp"

TEST_CASE("StateSpaceSimTest FlywheelSim", "[wpilibc][simulation]") {
  const wpi::math::LinearSystem<1, 1, 1> plant =
      wpi::math::Models::AngularVelocityFromSysId(0.02_V / 1_rad_per_s,
                                                  0.01_V / 1_rad_per_s_sq);
  wpi::sim::FlywheelSim sim{plant, wpi::math::DCMotor::Neo(2)};
  wpi::math::PIDController controller{0.2, 0.0, 0.0};
  wpi::math::SimpleMotorFeedforward<wpi::units::radian> feedforward{
      0_V, 0.02_V / 1_rad_per_s, 0.01_V / 1_rad_per_s_sq};
  wpi::QuadratureEncoder encoder{0, 1};
  wpi::sim::QuadratureEncoderSim encoderSim{encoder};
  wpi::TestPWMMotorController motor{0};

  wpi::sim::SystemcoreSim::ResetData();
  encoderSim.ResetData();

  for (int i = 0; i < 100; i++) {
    // RobotPeriodic runs first
    auto voltageOut = controller.Calculate(encoder.GetRate(), 200.0);
    motor.SetVoltage(wpi::units::volt_t{voltageOut} +
                     feedforward.Calculate(200_rad_per_s));

    // Then, SimulationPeriodic runs
    wpi::sim::SystemcoreSim::SetVInVoltage(
        wpi::sim::BatterySim::Calculate({sim.GetSupplyCurrent()}));
    sim.SetInput(wpi::math::Vectord<1>{
        motor.GetThrottle() *
        wpi::RobotController::GetBatteryVoltage().value()});
    sim.Update(20_ms);
    encoderSim.SetRate(sim.GetAngularVelocity().value());
  }

  REQUIRE(std::abs(200 - encoder.GetRate()) < 0.1);
}
