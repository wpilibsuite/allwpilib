import commands2
import pytest
from commands2.button import RobotModeTriggers
from hal import RobotMode
from wpilib import RobotState
from wpilib.simulation import DriverStationSim


def set_mode(mode: RobotMode, enabled: bool) -> None:
    DriverStationSim.set_robot_mode(mode)
    DriverStationSim.set_enabled(enabled)
    DriverStationSim.notify_new_data()
    # RobotState reports UNKNOWN until the user program has started
    RobotState.observe_user_program_starting()


@pytest.fixture(autouse=True)
def reset_driver_station():
    yield
    DriverStationSim.reset_data()
    DriverStationSim.notify_new_data()


# (mode, enabled) -> which trigger is expected to be true
@pytest.mark.parametrize(
    "mode, enabled, expected",
    [
        (RobotMode.AUTONOMOUS, True, "autonomous"),
        (RobotMode.TELEOPERATED, True, "teleop"),
        (RobotMode.UTILITY, True, "utility"),
        (RobotMode.AUTONOMOUS, False, "disabled"),
        (RobotMode.TELEOPERATED, False, "disabled"),
        (RobotMode.UTILITY, False, "disabled"),
    ],
)
def test_only_expected_trigger_is_true(
    scheduler: commands2.CommandScheduler,
    mode: RobotMode,
    enabled: bool,
    expected: str,
):
    set_mode(mode, enabled)

    for name in ("autonomous", "teleop", "disabled", "utility"):
        trigger = getattr(RobotModeTriggers, name)()
        assert trigger() == (name == expected), name


def test_trigger_follows_mode_changes(scheduler: commands2.CommandScheduler):
    teleop = RobotModeTriggers.teleop()

    set_mode(RobotMode.TELEOPERATED, True)
    assert teleop()

    set_mode(RobotMode.AUTONOMOUS, True)
    assert not teleop()

    set_mode(RobotMode.TELEOPERATED, False)
    assert not teleop()

    set_mode(RobotMode.TELEOPERATED, True)
    assert teleop()


def test_triggers_are_independent_instances():
    assert RobotModeTriggers.autonomous() is not RobotModeTriggers.autonomous()


def test_autonomous_binding_schedules_command(scheduler: commands2.CommandScheduler):
    command = commands2.Command()
    RobotModeTriggers.autonomous().on_true(command)

    set_mode(RobotMode.TELEOPERATED, True)
    scheduler.run()
    assert not scheduler.is_scheduled(command)

    set_mode(RobotMode.AUTONOMOUS, True)
    scheduler.run()
    assert scheduler.is_scheduled(command)


def test_disabled_binding_schedules_command(scheduler: commands2.CommandScheduler):
    command = commands2.Command()
    command.runs_when_disabled = lambda: True
    RobotModeTriggers.disabled().on_true(command)

    set_mode(RobotMode.TELEOPERATED, True)
    scheduler.run()
    assert not scheduler.is_scheduled(command)

    set_mode(RobotMode.TELEOPERATED, False)
    scheduler.run()
    assert scheduler.is_scheduled(command)
