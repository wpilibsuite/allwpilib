#!/usr/bin/env python3
#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

from typing import override

import wpimath
import wpilib

from drivetrain import Drivetrain


class MyRobot(wpilib.TimedRobot):
    def __init__(self) -> None:
        super().__init__()

        self.controller = wpilib.DualShock4Controller(0)
        self.mecanum = Drivetrain()

        # Slew rate limiters to make joystick inputs more gentle; 1/3 sec from 0 to 1.
        self.x_velocity_limiter = wpimath.SlewRateLimiter(3)
        self.y_velocity_limiter = wpimath.SlewRateLimiter(3)
        self.rot_limiter = wpimath.SlewRateLimiter(3)

    @override
    def autonomous_periodic(self) -> None:
        self.drive_with_joystick(False)
        self.mecanum.update_odometry()

    @override
    def teleop_periodic(self) -> None:
        self.drive_with_joystick(True)

    def drive_with_joystick(self, field_relative: bool) -> None:
        # Get the x velocity. We are inverting this because DualShock4 controllers return
        # negative values when we push forward.
        x_velocity = (
            -self.x_velocity_limiter.calculate(self.controller.get_left_y())
            * Drivetrain.MAX_VELOCITY
        )

        # Get the y velocity or sideways/strafe velocity. We are inverting this because
        # we want a positive value when we pull to the left. DualShock4 controllers
        # return positive values when you pull to the right by default.
        y_velocity = (
            -self.y_velocity_limiter.calculate(self.controller.get_left_x())
            * Drivetrain.MAX_VELOCITY
        )

        # Get the rate of angular rotation. We are inverting this because we want a
        # positive value when we pull to the left (remember, CCW is positive in
        # mathematics). DualShock4 controllers return positive values when you pull to
        # the right by default.
        rot = (
            -self.rot_limiter.calculate(self.controller.get_right_x())
            * Drivetrain.MAX_ANGULAR_VELOCITY
        )

        self.mecanum.drive(
            x_velocity, y_velocity, rot, field_relative, self.get_period()
        )
