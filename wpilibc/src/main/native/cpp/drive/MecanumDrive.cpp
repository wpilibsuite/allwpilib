// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drive/MecanumDrive.hpp"

#include <algorithm>
#include <string>
#include <utility>

#include "wpi/hardware/motor/MotorController.hpp"
#include "wpi/math/geometry/Translation2d.hpp"
#include "wpi/math/util/MathUtil.hpp"
#include "wpi/telemetry/TelemetryTable.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi;

MecanumDrive::MecanumDrive(MotorController& frontLeftMotor,
                           MotorController& rearLeftMotor,
                           MotorController& frontRightMotor,
                           MotorController& rearRightMotor)
    : MecanumDrive{[&](double output) { frontLeftMotor.SetThrottle(output); },
                   [&](double output) { rearLeftMotor.SetThrottle(output); },
                   [&](double output) { frontRightMotor.SetThrottle(output); },
                   [&](double output) { rearRightMotor.SetThrottle(output); }} {
}

MecanumDrive::MecanumDrive(std::function<void(double)> frontLeftMotor,
                           std::function<void(double)> rearLeftMotor,
                           std::function<void(double)> frontRightMotor,
                           std::function<void(double)> rearRightMotor)
    : RobotDriveBase{false},
      m_frontLeftMotor{std::move(frontLeftMotor)},
      m_rearLeftMotor{std::move(rearLeftMotor)},
      m_frontRightMotor{std::move(frontRightMotor)},
      m_rearRightMotor{std::move(rearRightMotor)} {
  SetSafetyEnabled(true);
}

MecanumDrive::~MecanumDrive() {
  UnregisterMotorSafety();
}

void MecanumDrive::DriveCartesian(double xVelocity, double yVelocity,
                                  double zRotation,
                                  wpi::math::Rotation2d gyroAngle) {
  if (!reported) {
    wpi::util::ReportUsage("RobotDrive", "MecanumCartesian");
    reported = true;
  }

  xVelocity = wpi::math::ApplyDeadband(xVelocity, m_deadband);
  yVelocity = wpi::math::ApplyDeadband(yVelocity, m_deadband);

  auto [frontLeft, frontRight, rearLeft, rearRight] =
      DriveCartesianIK(xVelocity, yVelocity, zRotation, gyroAngle);

  m_frontLeftOutput = frontLeft * m_maxOutput;
  m_rearLeftOutput = rearLeft * m_maxOutput;
  m_frontRightOutput = frontRight * m_maxOutput;
  m_rearRightOutput = rearRight * m_maxOutput;

  m_frontLeftMotor(m_frontLeftOutput);
  m_frontRightMotor(m_frontRightOutput);
  m_rearLeftMotor(m_rearLeftOutput);
  m_rearRightMotor(m_rearRightOutput);

  Feed();
}

void MecanumDrive::DrivePolar(double magnitude, wpi::math::Rotation2d angle,
                              double zRotation) {
  if (!reported) {
    wpi::util::ReportUsage("RobotDrive", "MecanumPolar");
    reported = true;
  }

  DriveCartesian(magnitude * angle.Cos(), magnitude * angle.Sin(), zRotation,
                 0_rad);
}

void MecanumDrive::StopMotor() {
  m_frontLeftOutput = 0.0;
  m_frontRightOutput = 0.0;
  m_rearLeftOutput = 0.0;
  m_rearRightOutput = 0.0;

  m_frontLeftMotor(0.0);
  m_frontRightMotor(0.0);
  m_rearLeftMotor(0.0);
  m_rearRightMotor(0.0);

  Feed();
}

MecanumDrive::WheelVelocities MecanumDrive::DriveCartesianIK(
    double xVelocity, double yVelocity, double zRotation,
    wpi::math::Rotation2d gyroAngle) {
  xVelocity = std::clamp(xVelocity, -1.0, 1.0);
  yVelocity = std::clamp(yVelocity, -1.0, 1.0);

  // Compensate for gyro angle.
  auto input = wpi::math::Translation2d{wpi::units::meter_t{xVelocity},
                                        wpi::units::meter_t{yVelocity}}
                   .RotateBy(-gyroAngle);

  double wheelVelocities[4];
  wheelVelocities[static_cast<int>(MotorType::FRONT_LEFT)] =
      input.X().value() - input.Y().value() - zRotation;
  wheelVelocities[static_cast<int>(MotorType::FRONT_RIGHT)] =
      input.X().value() + input.Y().value() + zRotation;
  wheelVelocities[static_cast<int>(MotorType::REAR_LEFT)] =
      input.X().value() + input.Y().value() - zRotation;
  wheelVelocities[static_cast<int>(MotorType::REAR_RIGHT)] =
      input.X().value() - input.Y().value() + zRotation;

  Desaturate(wheelVelocities);

  return {wheelVelocities[static_cast<int>(MotorType::FRONT_LEFT)],
          wheelVelocities[static_cast<int>(MotorType::FRONT_RIGHT)],
          wheelVelocities[static_cast<int>(MotorType::REAR_LEFT)],
          wheelVelocities[static_cast<int>(MotorType::REAR_RIGHT)]};
}

std::string MecanumDrive::GetDescription() const {
  return "MecanumDrive";
}

void MecanumDrive::LogTo(wpi::telemetry::TelemetryTable& table) const {
  table.Log("Front Left Motor Velocity", m_frontLeftOutput);
  table.Log("Front Right Motor Velocity", m_frontRightOutput);
  table.Log("Rear Left Motor Velocity", m_rearLeftOutput);
  table.Log("Rear Right Motor Velocity", m_rearRightOutput);
}

std::string_view MecanumDrive::GetTelemetryType() const {
  return "MecanumDrive";
}
