#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

from collections.abc import Callable
import math

from commands2 import Command, Subsystem
import wpilib
import wpilib_drivers
import wpimath

from constants import DriveConstants


class Drive(Subsystem):
    def __init__(self) -> None:
        """Creates a new Drive subsystem."""
        super().__init__()

        # The motors on the left side of the drive.
        self.left_leader = wpilib_drivers.PWMSparkMax(DriveConstants.LEFT_MOTOR1_PORT)
        self.left_follower = wpilib_drivers.PWMSparkMax(DriveConstants.LEFT_MOTOR2_PORT)

        # The motors on the right side of the drive.
        self.right_leader = wpilib_drivers.PWMSparkMax(DriveConstants.RIGHT_MOTOR1_PORT)
        self.right_follower = wpilib_drivers.PWMSparkMax(
            DriveConstants.RIGHT_MOTOR2_PORT
        )

        # The robot's drive
        self.drive = wpilib.DifferentialDrive(self.left_leader, self.right_leader)

        # The left-side drive encoder
        self.left_encoder = wpilib.QuadratureEncoder(
            DriveConstants.LEFT_ENCODER_PORTS[0],
            DriveConstants.LEFT_ENCODER_PORTS[1],
            DriveConstants.LEFT_ENCODER_REVERSED,
        )

        # The right-side drive encoder
        self.right_encoder = wpilib.QuadratureEncoder(
            DriveConstants.RIGHT_ENCODER_PORTS[0],
            DriveConstants.RIGHT_ENCODER_PORTS[1],
            DriveConstants.RIGHT_ENCODER_REVERSED,
        )

        self.imu = wpilib.OnboardIMU(wpilib.OnboardIMU.MountOrientation.FLAT)
        self.controller = wpimath.PIDController(
            DriveConstants.TURN_P, DriveConstants.TURN_I, DriveConstants.TURN_D
        )

        # Limits on how fast the robot turns, converted to radians for the motion profile
        self.turn_constraints = wpimath.Rotation2dTrapezoidProfile.Constraints(
            math.radians(DriveConstants.MAX_TURN_RATE_DEG_PER_S),
            math.radians(DriveConstants.MAX_TURN_ACCELERATION_DEG_PER_S_SQUARED),
        )

        # The turning motion profile's current setpoint
        self.turn_setpoint = wpimath.Rotation2dTrapezoidProfile.State()
        self.feedforward = wpimath.SimpleMotorFeedforwardMeters(
            DriveConstants.S, DriveConstants.V, DriveConstants.A
        )

        self.left_leader.add_follower(self.left_follower)
        self.right_leader.add_follower(self.right_follower)

        # We need to invert one side of the drivetrain so that positive voltages
        # result in both sides moving forward. Depending on how your robot's
        # gearbox is constructed, you might have to invert the left side instead.
        self.right_leader.set_inverted(True)

        # Sets the distance per pulse for the encoders
        self.left_encoder.set_distance_per_pulse(
            DriveConstants.ENCODER_DISTANCE_PER_PULSE
        )
        self.right_encoder.set_distance_per_pulse(
            DriveConstants.ENCODER_DISTANCE_PER_PULSE
        )

        # Set the controller to be continuous (because it is an angle controller)
        self.controller.enable_continuous_input(-180, 180)
        # Set the controller tolerance - the delta tolerance ensures the robot is stationary at the
        # setpoint before it is considered as having reached the reference
        self.controller.set_tolerance(
            DriveConstants.TURN_TOLERANCE_DEG,
            DriveConstants.TURN_RATE_TOLERANCE_DEG_PER_S,
        )

    def arcade_drive_command(
        self, fwd: Callable[[], float], rot: Callable[[], float]
    ) -> Command:
        """Returns a command that drives the robot with arcade controls.

        :param fwd: the commanded forward movement
        :param rot: the commanded rotation
        """
        # A split-stick arcade command, with forward/backward controlled by the left
        # hand, and turning controlled by the right.
        return self.run(lambda: self.drive.arcade_drive(fwd(), rot())).with_name(
            "arcadeDrive"
        )

    def drive_distance_command(self, distance: float, velocity: float) -> Command:
        """Returns a command that drives the robot forward a specified distance at a specified
        velocity.

        :param distance: The distance to drive forward in meters
        :param velocity: The fraction of max velocity at which to drive
        """
        return (
            self.run_once(
                lambda: (
                    self.left_encoder.reset(),
                    self.right_encoder.reset(),
                )
            )
            .and_then(self.run(lambda: self.drive.arcade_drive(velocity, 0)))
            .until(
                lambda: max(
                    self.left_encoder.get_distance(), self.right_encoder.get_distance()
                )
                >= distance
            )
            .finally_do(lambda interrupted: self.drive.arcade_drive(0, 0))
        )

    def turn_to_angle_command(self, angle_deg: float) -> Command:
        """Returns a command that turns to robot to the specified angle using a motion profile and
        PID controller.

        :param angleDeg: The angle to turn to
        """

        goal = wpimath.Rotation2dTrapezoidProfile.State(
            wpimath.Rotation2d.from_degrees(angle_deg), 0.0
        )

        def _reset() -> None:
            # Start the motion profile from the robot's current heading
            self.controller.reset()
            self.turn_setpoint = wpimath.Rotation2dTrapezoidProfile.State(
                self.imu.get_rotation2d(), 0.0
            )

        def _run() -> None:
            # Advance the setpoint one step along a motion profile toward the goal. The profile
            # turns whichever way around reaches the goal soonest.
            sample = wpimath.Rotation2dTrapezoidProfile.generate(
                self.turn_constraints, self.turn_setpoint, goal
            ).sample_at(wpilib.TimedRobot.DEFAULT_PERIOD)
            self.turn_setpoint = wpimath.Rotation2dTrapezoidProfile.State(
                sample.position, sample.velocity
            )

            rotation_output = self.controller.calculate(
                self.imu.get_rotation2d().degrees(),
                self.turn_setpoint.position.degrees(),
            )
            feedforward = self.feedforward.calculate(
                math.degrees(self.turn_setpoint.velocity)
            )
            self.drive.arcade_drive(
                0,
                rotation_output
                + feedforward / wpilib.RobotController.get_battery_voltage(),
            )

        def _done() -> bool:
            # The turn is done once the profile has reached the goal and the robot has settled
            # there
            return self.turn_setpoint == goal and self.controller.at_setpoint()

        return (
            self.start_run(_reset, _run)
            .until(_done)
            .finally_do(lambda interrupted: self.drive.arcade_drive(0, 0))
        )
