// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/framework/TimedRobot.hpp"
#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/geometry/Translation2d.hpp"
#include "wpi/math/trajectory/DrivetrainSplineTrajectory.hpp"
#include "wpi/math/trajectory/DrivetrainSplineTrajectoryGenerator.hpp"
#include "wpi/math/trajectory/TrajectoryConfig.hpp"
#include "wpi/smartdashboard/Field2d.hpp"
#include "wpi/telemetry/Telemetry.hpp"
#include "wpi/units/acceleration.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/velocity.hpp"

/**
 * Field2d trajectory snippets for wpilib-docs.
 * https://docs.wpilib.org/en/stable/docs/software/dashboards/glass/field2d-widget.html
 */
class Robot : public wpi::TimedRobot {
 public:
  Robot() {
    // Create the trajectory to display. Start at the origin facing the +X
    // direction, pass through two interior waypoints making an 's' curve, and
    // end 3 meters ahead of the start.
    wpi::math::DrivetrainSplineTrajectory trajectory =
        wpi::math::DrivetrainSplineTrajectoryGenerator::Generate(
            wpi::math::Pose2d{0_m, 0_m, 0_deg},
            {wpi::math::Translation2d{1_m, 1_m},
             wpi::math::Translation2d{2_m, -1_m}},
            wpi::math::Pose2d{3_m, 0_m, 0_deg},
            wpi::math::TrajectoryConfig{3_mps, 3_mps_sq});

    // Add the trajectory to the field as an object named "traj"
    field.GetObject("traj")->SetTrajectory(trajectory);
  }

  void RobotPeriodic() override {
    // Send the field, including the trajectory, to the dashboard
    wpi::telemetry::Log("Field", field);
  }

 private:
  wpi::Field2d field;
};

#ifndef RUNNING_WPILIB_TESTS
int main() {
  return wpi::StartRobot<Robot>();
}
#endif
