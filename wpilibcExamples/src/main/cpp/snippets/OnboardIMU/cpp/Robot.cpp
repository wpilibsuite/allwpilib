// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/framework/TimedRobot.hpp"
#include "wpi/hardware/imu/OnboardIMU.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/telemetry/Telemetry.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"

/**
 * Onboard IMU snippets for wpilib-docs.
 * https://docs.wpilib.org/en/stable/docs/software/hardware-apis/sensors/accelerometers-software.html
 */
class Robot : public wpi::TimedRobot {
 public:
  void TeleopPeriodic() override {
    // Gets the current acceleration in the X axis
    imu.GetAccelX();
    // Gets the current acceleration in the Y axis
    imu.GetAccelY();
    // Gets the current acceleration in the Z axis
    imu.GetAccelZ();

    // Gets the current yaw
    imu.GetYaw();

    // Gets the current angle in the X axis
    imu.GetAngleX();
    // Gets the current angle in the Y axis
    imu.GetAngleY();
    // Gets the current angle in the Z axis
    imu.GetAngleZ();

    // Gets the current angle as a Rotation2D
    imu.GetRotation2d();

    // Logs the yaw so a dashboard can display it as a compass
    wpi::telemetry::Log("IMU", imu);
  }

 private:
  // Creates an object for the Systemcore IMU
  wpi::OnboardIMU imu{wpi::OnboardIMU::MountOrientation::FLAT};
};

#ifndef RUNNING_WPILIB_TESTS
int main() {
  return wpi::StartRobot<Robot>();
}
#endif
