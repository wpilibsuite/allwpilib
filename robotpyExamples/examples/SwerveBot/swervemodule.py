#
# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.
#

import math

import wpilib
import wpilib_drivers
import wpimath

WHEEL_RADIUS = 0.0508
ENCODER_RESOLUTION = 4096
MODULE_MAX_ANGULAR_VELOCITY = math.pi
MODULE_MAX_ANGULAR_ACCELERATION = math.tau


class SwerveModule:
    def __init__(
        self,
        drive_motor_channel: int,
        turning_motor_channel: int,
        drive_encoder_channel_a: int,
        drive_encoder_channel_b: int,
        turning_encoder_channel_a: int,
        turning_encoder_channel_b: int,
    ) -> None:
        """Constructs a SwerveModule with a drive motor, turning motor, drive encoder and turning encoder.

        :param driveMotorChannel:      PWM output for the drive motor.
        :param turningMotorChannel:    PWM output for the turning motor.
        :param driveEncoderChannelA:   DIO input for the drive encoder channel A
        :param driveEncoderChannelB:   DIO input for the drive encoder channel B
        :param turningEncoderChannelA: DIO input for the turning encoder channel A
        :param turningEncoderChannelB: DIO input for the turning encoder channel B
        """
        self.drive_motor = wpilib_drivers.PWMSparkMax(drive_motor_channel)
        self.turning_motor = wpilib_drivers.PWMSparkMax(turning_motor_channel)

        self.drive_encoder = wpilib.QuadratureEncoder(
            drive_encoder_channel_a, drive_encoder_channel_b
        )
        self.turning_encoder = wpilib.QuadratureEncoder(
            turning_encoder_channel_a, turning_encoder_channel_b
        )

        # Gains are for example purposes only - must be determined for your own robot!
        self.drive_pid_controller = wpimath.PIDController(1, 0, 0)

        # Gains are for example purposes only - must be determined for your own robot!
        self.turning_pid_controller = wpimath.PIDController(1, 0, 0)

        # Limits on how fast the module turns. The turning setpoint follows a motion profile
        # within these limits instead of jumping straight to the desired angle.
        self.turning_constraints = wpimath.Rotation2dTrapezoidProfile.Constraints(
            MODULE_MAX_ANGULAR_VELOCITY, MODULE_MAX_ANGULAR_ACCELERATION
        )

        # The turning motion profile's current setpoint
        self.turning_setpoint = wpimath.Rotation2dTrapezoidProfile.State()

        # Gains are for example purposes only - must be determined for your own robot!
        self.drive_feedforward = wpimath.SimpleMotorFeedforwardMeters(1, 3)
        self.turn_feedforward = wpimath.SimpleMotorFeedforwardMeters(1, 0.5)

        # Set the distance per pulse for the drive encoder. We can simply use the
        # distance traveled for one rotation of the wheel divided by the encoder
        # resolution.
        self.drive_encoder.set_distance_per_pulse(
            math.tau * WHEEL_RADIUS / ENCODER_RESOLUTION
        )

        # Set the distance (in this case, angle) in radians per pulse for the turning encoder.
        # This is the the angle through an entire rotation (2 * pi) divided by the
        # encoder resolution.
        self.turning_encoder.set_distance_per_pulse(math.tau / ENCODER_RESOLUTION)

        # Limit the PID Controller's input range between -pi and pi and set the input
        # to be continuous.
        self.turning_pid_controller.enable_continuous_input(-math.pi, math.pi)

    def get_velocity(self) -> wpimath.SwerveModuleVelocity:
        """Returns the current velocity of the module.

        :returns: The current velocity of the module.
        """
        return wpimath.SwerveModuleVelocity(
            self.drive_encoder.get_rate(),
            wpimath.Rotation2d(self.turning_encoder.get_distance()),
        )

    def get_position(self) -> wpimath.SwerveModulePosition:
        """Returns the current position of the module.

        :returns: The current position of the module.
        """
        return wpimath.SwerveModulePosition(
            self.drive_encoder.get_distance(),
            wpimath.Rotation2d(self.turning_encoder.get_distance()),
        )

    def set_desired_velocity(
        self, desired_velocity: wpimath.SwerveModuleVelocity
    ) -> None:
        """Sets the desired velocity for the module.

        :param desiredVelocity: Desired state with velocity and angle.
        """

        encoder_rotation = wpimath.Rotation2d(self.turning_encoder.get_distance())

        # Optimize the desired velocity to avoid spinning further than 90 degrees, then scale
        # velocity by cosine of angle error. This scales down movement perpendicular to the desired
        # direction of travel that can occur when modules change directions. This results in
        # smoother driving.
        velocity = desired_velocity.optimize(encoder_rotation).cosine_scale(
            encoder_rotation
        )

        # Calculate the drive output from the drive PID controller.
        drive_output = self.drive_pid_controller.calculate(
            self.drive_encoder.get_rate(), velocity.velocity
        )

        drive_feedforward = self.drive_feedforward.calculate(velocity.velocity)

        # Advance the turning setpoint one step along a motion profile toward the desired angle.
        # The profile turns whichever way around reaches the desired angle soonest.
        turning_sample = wpimath.Rotation2dTrapezoidProfile.generate(
            self.turning_constraints,
            self.turning_setpoint,
            wpimath.Rotation2dTrapezoidProfile.State(velocity.angle, 0.0),
        ).sample_at(wpilib.TimedRobot.DEFAULT_PERIOD)
        self.turning_setpoint = wpimath.Rotation2dTrapezoidProfile.State(
            turning_sample.position, turning_sample.velocity
        )

        # Calculate the turning motor output from the turning PID controller.
        turn_output = self.turning_pid_controller.calculate(
            self.turning_encoder.get_distance(),
            self.turning_setpoint.position.radians(),
        )

        turn_feedforward = self.turn_feedforward.calculate(
            self.turning_setpoint.velocity
        )

        self.drive_motor.set_voltage(drive_output + drive_feedforward)
        self.turning_motor.set_voltage(turn_output + turn_feedforward)
