// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.simpledifferentialdrivesimulation;

import java.util.List;
import org.wpilib.driverstation.DualSenseController;
import org.wpilib.framework.TimedRobot;
import org.wpilib.math.controller.LTVUnicycleController;
import org.wpilib.math.filter.SlewRateLimiter;
import org.wpilib.math.geometry.Pose2d;
import org.wpilib.math.geometry.Rotation2d;
import org.wpilib.math.kinematics.ChassisAccelerations;
import org.wpilib.math.kinematics.ChassisVelocities;
import org.wpilib.math.trajectory.HolonomicSample;
import org.wpilib.math.trajectory.HolonomicTrajectory;
import org.wpilib.math.trajectory.Trajectory;
import org.wpilib.system.Timer;

public class Robot extends TimedRobot {
  private final DualSenseController controller = new DualSenseController(0);

  // Slew rate limiters to make joystick inputs more gentle; 1/3 sec from 0
  // to 1.
  private final SlewRateLimiter velocityLimiter = new SlewRateLimiter(3);
  private final SlewRateLimiter rotLimiter = new SlewRateLimiter(3);

  private final Drivetrain drive = new Drivetrain();
  private final LTVUnicycleController feedback = new LTVUnicycleController(0.020);
  private final Timer timer = new Timer();
  private final Trajectory<HolonomicSample> trajectory;

  /** Called once at the beginning of the robot program. */
  public Robot() {
    feedback.setTolerance(new Pose2d(0.1, 0.1, Rotation2d.fromDegrees(5.0)));

    // Stand-in for a pre-generated path. Replace this with a call to a
    // trajectory generator. Field poses use field center as the origin,
    // with zero heading toward the blue wall.
    trajectory =
        new HolonomicTrajectory(
            List.of(
                new HolonomicSample(
                    0.0,
                    new Pose2d(0.0, 0.0, Rotation2d.ZERO),
                    new ChassisVelocities(0.0, 0.0, 0.0),
                    new ChassisAccelerations(2.0, 0.0, 0.0)),
                new HolonomicSample(
                    1.0,
                    new Pose2d(1.0, 0.0, Rotation2d.ZERO),
                    new ChassisVelocities(2.0, 0.0, 0.0),
                    new ChassisAccelerations(0.0, 0.0, 0.0)),
                new HolonomicSample(
                    2.0,
                    new Pose2d(3.0, 0.0, Rotation2d.ZERO),
                    new ChassisVelocities(2.0, 0.0, 0.0),
                    new ChassisAccelerations(-2.0, 0.0, 0.0)),
                new HolonomicSample(
                    3.0,
                    new Pose2d(4.0, 0.0, Rotation2d.ZERO),
                    new ChassisVelocities(0.0, 0.0, 0.0),
                    new ChassisAccelerations(0.0, 0.0, 0.0))));
  }

  @Override
  public void robotPeriodic() {
    drive.periodic();
  }

  @Override
  public void autonomousStart() {
    timer.restart();
    drive.resetOdometry(trajectory.start().pose);
  }

  @Override
  public void autonomousPeriodic() {
    double elapsed = timer.get();
    HolonomicSample reference = trajectory.sampleAt(elapsed);
    ChassisVelocities velocities = feedback.calculate(drive.getPose(), reference);
    drive.drive(velocities.vx, velocities.omega);
  }

  @Override
  public void teleopPeriodic() {
    // Get the x velocity. We are inverting this because DualSense controllers
    // return negative values when we push forward.
    double xVelocity = -velocityLimiter.calculate(controller.getLeftY()) * Drivetrain.MAX_VELOCITY;

    // Get the rate of angular rotation. We are inverting this because we want a
    // positive value when we pull to the left (remember, CCW is positive in
    // mathematics). DualSense controllers return positive values when you pull
    // to the right by default.
    double rot = -rotLimiter.calculate(controller.getRightX()) * Drivetrain.MAX_ANGULAR_VELOCITY;
    drive.drive(xVelocity, rot);
  }

  @Override
  public void simulationPeriodic() {
    drive.simulationPeriodic();
  }

  @Override
  public void disabledStart() {
    // This just makes sure that our simulation code knows that the motor's off.
    drive.stop();
  }
}
