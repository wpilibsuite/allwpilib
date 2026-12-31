#!/usr/bin/env python3
#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

from typing import override

import telemetry
import wpilib
import wpimath


class MyRobot(wpilib.TimedRobot):
    """
    Field2d trajectory snippets for wpilib-docs.
    https://docs.wpilib.org/en/stable/docs/software/dashboards/glass/field2d-widget.html
    """

    def __init__(self) -> None:
        super().__init__()
        self.field = wpilib.Field2d()

        # Create the trajectory to display. Start at the origin facing the +X direction, pass
        # through two interior waypoints making an 's' curve, and end 3 meters ahead of the start.
        trajectory = wpimath.DrivetrainSplineTrajectoryGenerator.generate(
            wpimath.Pose2d(0, 0, 0),
            [wpimath.Translation2d(1, 1), wpimath.Translation2d(2, -1)],
            wpimath.Pose2d(3, 0, 0),
            wpimath.TrajectoryConfig(3.0, 3.0),
        )

        # Add the trajectory to the field as an object named "traj"
        self.field.get_object("traj").set_trajectory(trajectory)

    @override
    def robot_periodic(self) -> None:
        # Send the field, including the trajectory, to the dashboard
        telemetry.log("Field", self.field)
