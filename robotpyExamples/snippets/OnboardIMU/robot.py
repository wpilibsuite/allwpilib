#!/usr/bin/env python3
#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

from typing import override

import telemetry
import wpilib


class MyRobot(wpilib.TimedRobot):
    """
    On board IMU snippets for wpilib-docs.
    https://docs.wpilib.org/en/stable/docs/software/hardware-apis/sensors/accelerometers-software.html
    """

    def __init__(self) -> None:
        super().__init__()
        # Creates an object for the on board IMU
        self.imu = wpilib.OnboardIMU(wpilib.OnboardIMU.MountOrientation.FLAT)

    @override
    def teleop_periodic(self) -> None:
        # Gets the current acceleration in the X axis
        self.imu.get_accel_x()
        # Gets the current acceleration in the Y axis
        self.imu.get_accel_y()
        # Gets the current acceleration in the Z axis
        self.imu.get_accel_z()

        # Gets the current yaw
        self.imu.get_yaw()

        # Gets the current angle in the X axis
        self.imu.get_angle_x()
        # Gets the current angle in the Y axis
        self.imu.get_angle_y()
        # Gets the current angle in the Z axis
        self.imu.get_angle_z()

        # Gets the current angle as a Rotation2D
        self.imu.get_rotation2d()

        # Logs the yaw so a dashboard can display it as a compass
        telemetry.log("IMU", self.imu)
