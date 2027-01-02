// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string>

#include "wpi/math/controller/DifferentialDriveWheelVoltages.hpp"
#include "wpi/math/system/LinearSystem.hpp"
#include "wpi/math/system/Models.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_acceleration.hpp"
#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/time.hpp"
#include "wpi/units/velocity.hpp"
#include "wpi/units/voltage.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/UsageReporting.hpp"

namespace wpi::math {
/**
 * A helper class which computes the feedforward outputs for a differential
 * drive drivetrain.
 */
class WPILIB_DLLEXPORT DifferentialDriveFeedforward {
  inline static int instances = 0;

  wpi::math::LinearSystem<2, 2, 2> m_plant;

 public:
  /**
   * Creates a new DifferentialDriveFeedforward with the specified parameters.
   *
   * @param kvLinear The linear velocity gain in volts per (meters per second).
   * @param kaLinear The linear acceleration gain in volts per (meters per
   * second squared).
   * @param kvAngular The angular velocity gain in volts per (radians per
   * second).
   * @param kaAngular The angular acceleration gain in volts per (radians per
   * second squared).
   * @param trackwidth The distance between the differential drive's left and
   * right wheels, in meters.
   */
  constexpr DifferentialDriveFeedforward(
      decltype(1_V / 1_mps) kvLinear, decltype(1_V / 1_mps_sq) kaLinear,
      decltype(1_V / 1_rad_per_s) kvAngular,
      decltype(1_V / 1_rad_per_s_sq) kaAngular, wpi::units::meter_t trackwidth)
      // See Models::DifferentialDriveFromSysId(decltype(1_V / 1_mps),
      // decltype(1_V / 1_mps_sq), decltype(1_V / 1_rad_per_s), decltype(1_V /
      // 1_rad_per_s_sq))
      : DifferentialDriveFeedforward{kvLinear, kaLinear,
                                     kvAngular * 2.0 / trackwidth * 1_rad,
                                     kaAngular * 2.0 / trackwidth * 1_rad} {}

  /**
   * Creates a new DifferentialDriveFeedforward with the specified parameters.
   *
   * @param kvLinear The linear velocity gain in volts per (meters per second).
   * @param kaLinear The linear acceleration gain in volts per (meters per
   * second squared).
   * @param kvAngular The angular velocity gain in volts per (meters per
   * second of wheel velocity).
   * @param kaAngular The angular acceleration gain in volts per (meters per
   * second squared of wheel acceleration).
   */
  constexpr DifferentialDriveFeedforward(decltype(1_V / 1_mps) kvLinear,
                                         decltype(1_V / 1_mps_sq) kaLinear,
                                         decltype(1_V / 1_mps) kvAngular,
                                         decltype(1_V / 1_mps_sq) kaAngular)
      : m_plant{wpi::math::Models::DifferentialDriveFromSysId(
            kvLinear, kaLinear, kvAngular, kaAngular)},
        kvLinear{kvLinear},
        kaLinear{kaLinear},
        kvAngular{kvAngular},
        kaAngular{kaAngular} {
    if !consteval {
      ++instances;
      wpi::util::ReportUsage("DifferentialDriveFeedforward",
                             std::to_string(instances));
    }
  }

  /**
   * Calculates the differential drive feedforward inputs given velocity
   * references.
   *
   * @param currentLeftVelocity The current left velocity of the differential
   * drive in meters/second.
   * @param nextLeftVelocity The next left velocity of the differential drive in
   * meters/second.
   * @param currentRightVelocity The current right velocity of the differential
   * drive in meters/second.
   * @param nextRightVelocity The next right velocity of the differential drive
   * in meters/second.
   * @param dt Discretization timestep.
   */
  DifferentialDriveWheelVoltages Calculate(
      wpi::units::meters_per_second_t currentLeftVelocity,
      wpi::units::meters_per_second_t nextLeftVelocity,
      wpi::units::meters_per_second_t currentRightVelocity,
      wpi::units::meters_per_second_t nextRightVelocity,
      wpi::units::second_t dt);

  decltype(1_V / 1_mps) kvLinear;
  decltype(1_V / 1_mps_sq) kaLinear;
  decltype(1_V / 1_mps) kvAngular;
  decltype(1_V / 1_mps_sq) kaAngular;
};
}  // namespace wpi::math

#include "wpi/math/controller/proto/DifferentialDriveFeedforwardProto.hpp"
#include "wpi/math/controller/struct/DifferentialDriveFeedforwardStruct.hpp"
