// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.examples.swervebot;

import org.wpilib.driverstation.XboxController;
import org.wpilib.framework.TimedRobot;
import org.wpilib.math.filter.SlewRateLimiter;
import org.wpilib.math.util.MathUtil;

public class Robot extends TimedRobot {
  private final XboxController controller = new XboxController(0);
  private final Drivetrain swerve = new Drivetrain();

  // Slew rate limiters to make joystick inputs more gentle; 1/3 sec from 0 to 1.
  private final SlewRateLimiter xVelocityLimiter = new SlewRateLimiter(3);
  private final SlewRateLimiter yVelocityLimiter = new SlewRateLimiter(3);
  private final SlewRateLimiter rotLimiter = new SlewRateLimiter(3);

  @Override
  public void autonomousPeriodic() {
    driveWithJoystick(false);
    swerve.updateOdometry();
  }

  @Override
  public void teleopPeriodic() {
    driveWithJoystick(true);
  }

  private void driveWithJoystick(boolean fieldRelative) {
    // Get the x velocity. We are inverting this because Xbox controllers return
    // negative values when we push forward.
    final var xVelocity =
        -xVelocityLimiter.calculate(MathUtil.applyDeadband(controller.getLeftY(), 0.02))
            * Drivetrain.MAX_VELOCITY;

    // Get the y velocity or sideways/strafe velocity. We are inverting this because
    // we want a positive value when we pull to the left. Xbox controllers
    // return positive values when you pull to the right by default.
    final var yVelocity =
        -yVelocityLimiter.calculate(MathUtil.applyDeadband(controller.getLeftX(), 0.02))
            * Drivetrain.MAX_VELOCITY;

    // Get the rate of angular rotation. We are inverting this because we want a
    // positive value when we pull to the left (remember, CCW is positive in
    // mathematics). Xbox controllers return positive values when you pull to
    // the right by default.
    final var rot =
        -rotLimiter.calculate(MathUtil.applyDeadband(controller.getRightX(), 0.02))
            * Drivetrain.MAX_ANGULAR_VELOCITY;

    swerve.drive(xVelocity, yVelocity, rot, fieldRelative, getPeriod());
  }
}
