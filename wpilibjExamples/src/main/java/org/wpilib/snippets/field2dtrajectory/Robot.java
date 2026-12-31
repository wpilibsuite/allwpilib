// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.snippets.field2dtrajectory;

import java.util.List;
import org.wpilib.framework.TimedRobot;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.geometry.Translation2d;
import org.wpilib.math.trajectory.DrivetrainSplineTrajectory;
import org.wpilib.math.trajectory.DrivetrainSplineTrajectoryGenerator;
import org.wpilib.math.trajectory.TrajectoryConfig;
import org.wpilib.smartdashboard.Field2d;
import org.wpilib.telemetry.Telemetry;

/**
 * Field2d trajectory snippets for wpilib-docs.
 * https://docs.wpilib.org/en/stable/docs/software/dashboards/glass/field2d-widget.html
 */
public class Robot extends TimedRobot {
  private final Field2d field = new Field2d();

  /** Called once at the beginning of the robot program. */
  public Robot() {
    // Create the trajectory to display. Start at the origin facing the +X direction, pass through
    // two interior waypoints making an 's' curve, and end 3 meters ahead of the start.
    DrivetrainSplineTrajectory trajectory =
        DrivetrainSplineTrajectoryGenerator.generate(
            new Pose2d(0, 0, Rotation2d.ZERO),
            List.of(new Translation2d(1, 1), new Translation2d(2, -1)),
            new Pose2d(3, 0, Rotation2d.ZERO),
            new TrajectoryConfig(3.0, 3.0));

    // Add the trajectory to the field as an object named "traj"
    field.getObject("traj").setTrajectory(trajectory);
  }

  @Override
  public void robotPeriodic() {
    // Send the field, including the trajectory, to the dashboard
    Telemetry.log("Field", field);
  }
}
