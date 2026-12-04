// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/estimator/DifferentialDrivePoseEstimator.hpp"

#include <string>

#include "wpi/math/estimator/PoseEstimator.hpp"
#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/kinematics/DifferentialDriveOdometry.hpp"
#include "wpi/units/length.hpp"
#include "wpi/util/UsageReporting.hpp"
#include "wpi/util/array.hpp"

using namespace wpi::math;

DifferentialDrivePoseEstimator::DifferentialDrivePoseEstimator(
    const Rotation2d& gyroAngle, wpi::units::meter_t leftDistance,
    wpi::units::meter_t rightDistance, const Pose2d& initialPose)
    : DifferentialDrivePoseEstimator{gyroAngle,          leftDistance,
                                     rightDistance,      initialPose,
                                     {0.02, 0.02, 0.01}, {0.1, 0.1, 0.1}} {}

DifferentialDrivePoseEstimator::DifferentialDrivePoseEstimator(
    const Rotation2d& gyroAngle, wpi::units::meter_t leftDistance,
    wpi::units::meter_t rightDistance, const Pose2d& initialPose,
    const wpi::util::array<double, 3>& stateStdDevs,
    const wpi::util::array<double, 3>& visionMeasurementStdDevs)
    : PoseEstimator(DifferentialDriveOdometry{gyroAngle, leftDistance,
                                              rightDistance, initialPose},
                    stateStdDevs, visionMeasurementStdDevs) {
  ResetPose(initialPose);

  ++instances;
  wpi::util::ReportUsage("DifferentialDrivePoseEstimator",
                         std::to_string(instances));
}
