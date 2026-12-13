#!/usr/bin/env python3
#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

from typing import override

import wpilib
import wpimath
import wpimath.units

from drivetrain import Drivetrain


class MyRobot(wpilib.TimedRobot):
    def __init__(self) -> None:
        super().__init__()
        self.controller = wpilib.DualSenseController(0)

        # Slew rate limiters to make joystick inputs more gentle; 1/3 sec from 0
        # to 1.
        self.velocity_limiter = wpimath.SlewRateLimiter(3)
        self.rot_limiter = wpimath.SlewRateLimiter(3)

        self.drive = Drivetrain()
        self.feedback = wpimath.LTVUnicycleController(0.020)
        self.feedback.set_tolerance(
            wpimath.Pose2d(0.1, 0.1, wpimath.units.degrees_to_radians(5.0))
        )
        self.timer = wpilib.Timer()

        # Called once at the beginning of the robot program.
        # Stand-in for a pre-generated path. Replace this with a call to a
        # trajectory generator. Field poses use field center as the origin,
        # with zero heading toward the blue wall.
        self.trajectory = wpimath.HolonomicTrajectory(
            [
                wpimath.HolonomicSample(
                    0.0,
                    wpimath.Pose2d(0.0, 0.0, 0.0),
                    wpimath.ChassisVelocities(0.0, 0.0, 0.0),
                    wpimath.ChassisAccelerations(2.0, 0.0, 0.0),
                ),
                wpimath.HolonomicSample(
                    1.0,
                    wpimath.Pose2d(1.0, 0.0, 0.0),
                    wpimath.ChassisVelocities(2.0, 0.0, 0.0),
                    wpimath.ChassisAccelerations(0.0, 0.0, 0.0),
                ),
                wpimath.HolonomicSample(
                    2.0,
                    wpimath.Pose2d(3.0, 0.0, 0.0),
                    wpimath.ChassisVelocities(2.0, 0.0, 0.0),
                    wpimath.ChassisAccelerations(-2.0, 0.0, 0.0),
                ),
                wpimath.HolonomicSample(
                    3.0,
                    wpimath.Pose2d(4.0, 0.0, 0.0),
                    wpimath.ChassisVelocities(0.0, 0.0, 0.0),
                    wpimath.ChassisAccelerations(0.0, 0.0, 0.0),
                ),
            ]
        )

    @override
    def robot_periodic(self) -> None:
        self.drive.periodic()

    @override
    def autonomous_start(self) -> None:
        self.timer.restart()
        self.drive.reset_odometry(self.trajectory.start().pose)

    @override
    def autonomous_periodic(self) -> None:
        elapsed = self.timer.get()
        reference = self.trajectory.sample_at(elapsed)
        velocities = self.feedback.calculate(self.drive.get_pose(), reference)
        self.drive.drive(velocities.vx, velocities.omega)

    @override
    def teleop_periodic(self) -> None:
        # Get the x velocity. We are inverting this because DualSense controllers
        # return negative values when we push forward.
        x_velocity = (
            -self.velocity_limiter.calculate(self.controller.get_left_y())
            * Drivetrain.MAX_VELOCITY
        )

        # Get the rate of angular rotation. We are inverting this because we want a
        # positive value when we pull to the left (remember, CCW is positive in
        # mathematics). DualSense controllers return positive values when you pull
        # to the right by default.
        rot = (
            -self.rot_limiter.calculate(self.controller.get_right_x())
            * Drivetrain.MAX_ANGULAR_VELOCITY
        )
        self.drive.drive(x_velocity, rot)

    @override
    def simulation_periodic(self) -> None:
        self.drive.simulation_periodic()

    @override
    def disabled_start(self) -> None:
        # This just makes sure that our simulation code knows that the motor's off.
        self.drive.stop()
