// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/estimator/MecanumDrivePoseEstimator3d.hpp"

#include <string>

#include "wpi/math/estimator/PoseEstimator3d.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/kinematics/MecanumDriveKinematics.hpp"
#include "wpi/math/kinematics/MecanumDriveOdometry3d.hpp"
#include "wpi/math/kinematics/MecanumDriveWheelPositions.hpp"
#include "wpi/util/UsageReporting.hpp"
#include "wpi/util/array.hpp"

using namespace wpi::math;

wpi::math::MecanumDrivePoseEstimator3d::MecanumDrivePoseEstimator3d(
    MecanumDriveKinematics& kinematics, const Rotation3d& gyroAngle,
    const MecanumDriveWheelPositions& wheelPositions, const Pose3d& initialPose)
    : MecanumDrivePoseEstimator3d{
          kinematics,           gyroAngle,
          wheelPositions,       initialPose,
          {0.1, 0.1, 0.1, 0.1}, {0.45, 0.45, 0.45, 0.45}} {}

wpi::math::MecanumDrivePoseEstimator3d::MecanumDrivePoseEstimator3d(
    MecanumDriveKinematics& kinematics, const Rotation3d& gyroAngle,
    const MecanumDriveWheelPositions& wheelPositions, const Pose3d& initialPose,
    const wpi::util::array<double, 4>& stateStdDevs,
    const wpi::util::array<double, 4>& visionMeasurementStdDevs)
    : PoseEstimator3d(MecanumDriveOdometry3d{kinematics, gyroAngle,
                                             wheelPositions, initialPose},
                      stateStdDevs, visionMeasurementStdDevs) {
  ResetPose(initialPose);

  ++instances;
  wpi::util::ReportUsage("MecanumDrivePoseEstimator3d",
                         std::to_string(instances));
}
