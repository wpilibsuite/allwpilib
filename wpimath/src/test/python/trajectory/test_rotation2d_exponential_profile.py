# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.

import math

from wpimath import (
    ExponentialProfileRadians,
    Rotation2d,
    Rotation2dExponentialProfile,
    Rotation2dExponentialProfileSample,
    SimpleMotorFeedforward,
)

DT = 0.01  # 10 ms
K_V = 1.0
K_A = 0.5

CONSTRAINTS = ExponentialProfileRadians.Constraints.from_characteristics(
    12.0, K_V, K_A
)
FEEDFORWARD = SimpleMotorFeedforward(0.0, K_V, K_A, DT)


def run(state, goal, velocity_sign):
    """
    Runs the profile as a reference filter, regenerating it from the previous
    sample every DT, and returns the number of steps until the goal is reached.
    """
    for i in range(10000):
        if state == goal:
            return i

        sample = Rotation2dExponentialProfile.generate(
            CONSTRAINTS, state, goal
        ).sample_at(DT)
        next_state = Rotation2dExponentialProfile.State(
            sample.position, sample.velocity
        )

        # Every step must be feasible under the input limit
        assert (
            abs(FEEDFORWARD.calculate(state.velocity, next_state.velocity))
            <= CONSTRAINTS.max_input + 1e-9
        )

        if velocity_sign != 0.0:
            assert next_state.velocity * velocity_sign >= -1e-10

        state = next_state

    raise AssertionError("Profile never reached the goal")


def test_constraints_type():
    assert (
        Rotation2dExponentialProfile.Constraints
        is ExponentialProfileRadians.Constraints
    )


def test_repr():
    state = Rotation2dExponentialProfile.State(Rotation2d(0.5), 0.25)
    assert repr(state) == (
        "Rotation2dExponentialProfile.State(position=Rotation2d(0.5), velocity=0.25)"
    )

    sample = Rotation2dExponentialProfileSample(1.0, Rotation2d(0.5), 0.25, -0.5, 6.0)
    assert repr(sample) == (
        "Rotation2dExponentialProfileSample(time=1, position=Rotation2d(0.5), "
        "velocity=0.25, acceleration=-0.5, input=6)"
    )


def test_crosses_wrap_point():
    current = Rotation2dExponentialProfile.State(Rotation2d.from_degrees(170.0), 0.0)
    goal = Rotation2dExponentialProfile.State(Rotation2d.from_degrees(-170.0), 0.0)

    profile = Rotation2dExponentialProfile.generate(CONSTRAINTS, current, goal)

    # The short way is +20° through 180°, not -340° through 0°
    linear = ExponentialProfileRadians.generate(
        CONSTRAINTS,
        ExponentialProfileRadians.State(0.0, 0.0),
        ExponentialProfileRadians.State(math.radians(20.0), 0.0),
    )
    assert math.isclose(linear.duration(), profile.duration(), abs_tol=1e-12)

    # The positive direction is taken the whole way
    run(current, goal, 1.0)


def test_continues_forward_when_faster():
    # Moving near max velocity toward a goal 170° behind. Stopping and
    # reversing takes longer than continuing forward 190°.
    current = Rotation2dExponentialProfile.State(Rotation2d(), 11.0)
    goal = Rotation2dExponentialProfile.State(Rotation2d.from_degrees(-170.0), 0.0)

    profile = Rotation2dExponentialProfile.generate(CONSTRAINTS, current, goal)

    start = ExponentialProfileRadians.State(0.0, 11.0)
    forward = ExponentialProfileRadians.generate(
        CONSTRAINTS, start, ExponentialProfileRadians.State(math.radians(190.0), 0.0)
    )
    reverse = ExponentialProfileRadians.generate(
        CONSTRAINTS, start, ExponentialProfileRadians.State(math.radians(-170.0), 0.0)
    )
    assert forward.duration() < reverse.duration()
    assert math.isclose(forward.duration(), profile.duration(), abs_tol=1e-12)

    # Regenerating every step keeps choosing the forward branch, so the
    # mechanism never reverses and arrives when the first profile said it would
    steps = run(current, goal, 1.0)
    assert math.isclose(profile.duration(), steps * DT, abs_tol=2.0 * DT)


def test_prefers_positive_direction_on_tie():
    current = Rotation2dExponentialProfile.State(Rotation2d(), 0.0)
    goal = Rotation2dExponentialProfile.State(Rotation2d(math.pi), 0.0)

    profile = Rotation2dExponentialProfile.generate(CONSTRAINTS, current, goal)
    assert profile.sample_at(0.1).velocity > 0.0


def test_matches_linear_profile_on_circle():
    current = Rotation2dExponentialProfile.State(Rotation2d.from_degrees(150.0), 2.0)
    goal = Rotation2dExponentialProfile.State(Rotation2d.from_degrees(-120.0), -1.0)

    profile = Rotation2dExponentialProfile.generate(CONSTRAINTS, current, goal)
    linear = ExponentialProfileRadians.generate(
        CONSTRAINTS,
        ExponentialProfileRadians.State(0.0, 2.0),
        ExponentialProfileRadians.State(math.radians(90.0), -1.0),
    )
    assert math.isclose(linear.duration(), profile.duration(), abs_tol=1e-12)

    t = 0.0
    while t <= profile.duration() + 0.1:
        sample = profile.sample_at(t)
        expected = linear.sample_at(t)
        error = current.position.rotate_by(Rotation2d(expected.position)) - (
            sample.position
        )
        assert math.isclose(error.radians(), 0.0, abs_tol=1e-12)
        assert math.isclose(expected.velocity, sample.velocity, abs_tol=1e-12)
        assert math.isclose(expected.acceleration, sample.acceleration, abs_tol=1e-12)
        assert expected.input == sample.input
        t += 0.01

    # The end is exactly the goal angle
    assert profile.sample_at(profile.duration() + 1.0).position == goal.position
