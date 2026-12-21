// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <numbers>

#include "wpi/drivers/motor/PWMSparkMax.hpp"
#include "wpi/driverstation/Joystick.hpp"
#include "wpi/framework/TimedRobot.hpp"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"
#include "wpi/telemetry/Telemetry.hpp"

/**
 * This sample program shows how to control a motor using a joystick. In the
 * teleoperated part of the program, the joystick is read and the value is
 * written to the motor.
 *
 * Joystick analog values range from -1 to 1 and motor controller inputs as
 * range from -1 to 1 making it easy to work together.
 *
 * In addition, the encoder value of an encoder connected to ports 0 and 1 is
 * consistently sent to the Dashboard.
 *
 * Finally, short code snippets show how to invert the motor direction and how
 * to use the motor safety for frc-docs.
 * https://docs.wpilib.org/en/stable/docs/software/hardware-apis/motors/wpi-drive-classes.html
 */
class Robot : public wpi::TimedRobot {
 public:
  void TeleopPeriodic() override { motor.SetThrottle(stick.GetY()); }

  /*
   * The RobotPeriodic function is called every control packet no matter the
   * robot mode.
   */
  void RobotPeriodic() override {
    wpi::telemetry::Log("QuadratureEncoder", encoder.GetDistance());
  }

  Robot() {
    // Use SetDistancePerPulse to set the multiplier for GetDistance
    // This is set up assuming a 6 inch wheel with a 360 CPR encoder.
    encoder.SetDistancePerPulse((std::numbers::pi * 6) / 360.0);

    // show motor inversion
    motor.SetInverted(true);

    // show motor safety features
    motor.SetSafetyEnabled(true);
    motor.SetSafetyEnabled(false);
    motor.SetExpiration(0.1_s);
    motor.Feed();
  }

 private:
  wpi::Joystick stick{0};
  wpi::PWMSparkMax motor{0};
  wpi::QuadratureEncoder encoder{0, 1};
};

#ifndef RUNNING_WPILIB_TESTS
int main() {
  return wpi::StartRobot<Robot>();
}
#endif
