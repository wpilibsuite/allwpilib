# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.

import math

from wpimath import (
    Rotation2d,
    Rotation2dTrapezoidProfile,
    Rotation2dTrapezoidProfileSample,
    TrapezoidProfileRadians,
    TrapezoidProfileRadiansConstraints,
)

DT = 0.01  # 10 ms


def run(constraints, state, goal, velocity_sign):
    """
    Runs the profile as a reference filter, regenerating it from the previous
    sample every DT, and returns the number of steps until the goal is reached.
    """
    for i in range(10000):
        if state == goal:
            return i

        sample = Rotation2dTrapezoidProfile.generate(
            constraints, state, goal
        ).sample_at(DT)
        next_state = Rotation2dTrapezoidProfile.State(sample.position, sample.velocity)

        # Every step must be feasible under the acceleration limit
        assert (
            abs(next_state.velocity - state.velocity)
            <= constraints.max_acceleration * DT + 1e-10
        )

        if velocity_sign != 0.0:
            assert next_state.velocity * velocity_sign >= -1e-10

        state = next_state

    raise AssertionError("Profile never reached the goal")


def test_constraints_type():
    assert Rotation2dTrapezoidProfile.Constraints is TrapezoidProfileRadiansConstraints


def test_repr():
    state = Rotation2dTrapezoidProfile.State(Rotation2d(0.5), 0.25)
    assert repr(state) == (
        "Rotation2dTrapezoidProfile.State(position=Rotation2d(0.5), velocity=0.25)"
    )

    sample = Rotation2dTrapezoidProfileSample(1.0, Rotation2d(0.5), 0.25, -0.5)
    assert repr(sample) == (
        "Rotation2dTrapezoidProfileSample(time=1, position=Rotation2d(0.5), "
        "velocity=0.25, acceleration=-0.5)"
    )


def test_crosses_wrap_point():
    constraints = Rotation2dTrapezoidProfile.Constraints(1.0, 1.0)
    current = Rotation2dTrapezoidProfile.State(Rotation2d.from_degrees(170.0), 0.0)
    goal = Rotation2dTrapezoidProfile.State(Rotation2d.from_degrees(-170.0), 0.0)

    profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal)

    # The short way is +20° through 180°, not -340° through 0°
    linear = TrapezoidProfileRadians.generate(
        constraints,
        TrapezoidProfileRadians.State(0.0, 0.0),
        TrapezoidProfileRadians.State(math.radians(20.0), 0.0),
    )
    assert math.isclose(linear.duration(), profile.duration(), abs_tol=1e-12)

    # The positive direction is taken the whole way
    run(constraints, current, goal, 1.0)


def test_continues_forward_when_faster():
    # Moving at max velocity toward a goal 170° behind. Stopping and reversing
    # takes about 5.5 s, while continuing forward 190° takes about 3.8 s.
    constraints = Rotation2dTrapezoidProfile.Constraints(1.0, 1.0)
    current = Rotation2dTrapezoidProfile.State(Rotation2d(), 1.0)
    goal = Rotation2dTrapezoidProfile.State(Rotation2d.from_degrees(-170.0), 0.0)

    profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal)

    start = TrapezoidProfileRadians.State(0.0, 1.0)
    forward = TrapezoidProfileRadians.generate(
        constraints, start, TrapezoidProfileRadians.State(math.radians(190.0), 0.0)
    )
    reverse = TrapezoidProfileRadians.generate(
        constraints, start, TrapezoidProfileRadians.State(math.radians(-170.0), 0.0)
    )
    assert forward.duration() < reverse.duration()
    assert math.isclose(forward.duration(), profile.duration(), abs_tol=1e-12)

    # Regenerating every step keeps choosing the forward branch, so the
    # mechanism never reverses and arrives when the first profile said it would
    steps = run(constraints, current, goal, 1.0)
    assert math.isclose(profile.duration(), steps * DT, abs_tol=2.0 * DT)


def test_prefers_positive_direction_on_tie():
    constraints = Rotation2dTrapezoidProfile.Constraints(1.0, 1.0)
    current = Rotation2dTrapezoidProfile.State(Rotation2d(), 0.0)
    goal = Rotation2dTrapezoidProfile.State(Rotation2d(math.pi), 0.0)

    profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal)
    assert profile.sample_at(0.1).velocity > 0.0


def test_matches_linear_profile_on_circle():
    constraints = Rotation2dTrapezoidProfile.Constraints(2.0, 3.0)
    current = Rotation2dTrapezoidProfile.State(Rotation2d.from_degrees(150.0), 0.5)
    goal = Rotation2dTrapezoidProfile.State(Rotation2d.from_degrees(-120.0), -0.25)

    profile = Rotation2dTrapezoidProfile.generate(constraints, current, goal)
    linear = TrapezoidProfileRadians.generate(
        constraints,
        TrapezoidProfileRadians.State(0.0, 0.5),
        TrapezoidProfileRadians.State(math.radians(90.0), -0.25),
    )
    assert math.isclose(linear.duration(), profile.duration(), abs_tol=1e-12)

    t = 0.0
    while t <= profile.duration() + 0.1:
        sample = profile.sample_at(t)
        expected = linear.sample_at(t)
        assert current.position.rotate_by(Rotation2d(expected.position)) == (
            sample.position
        )
        assert math.isclose(expected.velocity, sample.velocity, abs_tol=1e-12)
        assert math.isclose(expected.acceleration, sample.acceleration, abs_tol=1e-12)
        t += 0.05

    # The end is exactly the goal angle
    assert profile.sample_at(profile.duration() + 1.0).position == goal.position
