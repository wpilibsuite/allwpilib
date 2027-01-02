from wpilib import RobotState

from .trigger import Trigger


class RobotModeTriggers:
    """
    Static :class:`Trigger` factories for running callbacks when the robot mode changes.
    """

    @staticmethod
    def autonomous() -> Trigger:
        """
        Returns a trigger that is true when the robot is enabled in autonomous mode.

        :returns: a trigger that is true when the robot is enabled in autonomous mode
        """
        return Trigger(RobotState.is_autonomous_enabled)

    @staticmethod
    def teleop() -> Trigger:
        """
        Returns a trigger that is true when the robot is enabled in teleop mode.

        :returns: a trigger that is true when the robot is enabled in teleop mode
        """
        return Trigger(RobotState.is_teleop_enabled)

    @staticmethod
    def disabled() -> Trigger:
        """
        Returns a trigger that is true when the robot is disabled.

        :returns: a trigger that is true when the robot is disabled
        """
        return Trigger(RobotState.is_disabled)

    @staticmethod
    def utility() -> Trigger:
        """
        Returns a trigger that is true when the robot is enabled in utility mode.

        :returns: a trigger that is true when the robot is enabled in utility mode
        """
        return Trigger(RobotState.is_utility_enabled)
