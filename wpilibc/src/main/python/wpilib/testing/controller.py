import contextlib
import threading
import time

import pytest

from .. import RobotBase
from ..simulation import (
    DriverStationSim,
    step_timing,
    step_timing_async,
)
from hal import RobotMode, opmode_get_robot_mode
from hal.simulation import is_program_start_ready

from . import OpMode

_ROBOT_TIMEOUT = 30.0


class RobotTestController:
    """
    Use this object to control the robot's state during tests
    """

    def __init__(self, reraise, robot: RobotBase):
        self._reraise = reraise

        self._thread: threading.Thread | None = None
        self._robot = robot

        self._robot_finished = False

    def _robot_thread(self, robot: RobotBase):
        with self._reraise(catch=True):
            assert robot is not None  # shouldn't happen...

            try:
                robot.start_competition()
                assert self._robot_finished
            finally:
                # always call end_competition or python hangs
                robot.end_competition()
                del robot

    @contextlib.contextmanager
    def run_robot(self):
        """
        Use this in a "with" statement to start your robot code at the
        beginning of the with block, and end your robot code at the end
        of the with block.
        """

        # remove robot reference so it gets cleaned up when gc.collect() is called
        robot = self._robot
        assert robot is not None
        self._robot = None

        self._thread = th = threading.Thread(
            target=self._robot_thread, args=(robot,), daemon=True
        )
        th.start()

        # The robot can fail before signaling HAL or before arming its first
        # notifier. Observe thread exit throughout both startup phases.
        deadline = time.monotonic() + _ROBOT_TIMEOUT
        while th.is_alive() and not is_program_start_ready():
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise AssertionError("robot never started")
            th.join(timeout=min(0.01, remaining))
        error = self._reraise.exception
        if error is not None:
            raise error
        assert th.is_alive(), "robot never started"

        try:
            # in this block you should tell the sim to do sim things
            yield
        finally:
            self._robot_finished = True
            robot.end_competition()

            if isinstance(self._reraise.exception, RuntimeError):
                if str(self._reraise.exception).startswith(
                    "HAL: A handle parameter was passed incorrectly"
                ):
                    msg = (
                        "Do not reuse HAL objects in tests! This error may occur if you"
                        " stored a motor/sensor as a global or as a class variable"
                        " outside of a method."
                    )
                    if hasattr(Exception, "add_note"):
                        self._reraise.exception.add_note(f"*** {msg}")
                    else:
                        e = self._reraise.exception
                        self._reraise.reset()
                        raise RuntimeError(msg) from e

        # Increment time by 1 second to ensure that any notifiers fire
        step_timing_async(1.0)

        # the robot thread should exit quickly
        th.join(timeout=_ROBOT_TIMEOUT)
        if th.is_alive():
            pytest.fail(f"robot did not exit within {_ROBOT_TIMEOUT:g} seconds")

        self._robot = None
        self._thread = None

    @property
    def robot_is_alive(self) -> bool:
        """
        True if the robot code is alive
        """
        th = self._thread
        if not th:
            return False

        return th.is_alive()

    def step_timing(
        self,
        *,
        seconds: float,
        autonomous: bool | None = None,
        enabled: bool,
        opmode: OpMode | None = None,
        assert_alive: bool = True,
    ) -> float:
        """
        This utility will increment simulated time, while pretending that
        there's a driver station connected and delivering new packets
        every 0.2 seconds.

        :param seconds:    Number of seconds to run (will step in increments of 0.2)
        :param autonomous: Tell the robot that it is in autonomous mode
        :param enabled:    Tell the robot that it is enabled
        :param opmode:     Select a :class:`wpilib.testing.OpMode` by its name
                           and robot mode, instead of specifying ``autonomous``.
                           Its ID is resolved on the running robot.

        Specify exactly one of ``autonomous`` or ``opmode``.

        :returns: Number of seconds time was incremented
        """

        assert self.robot_is_alive, "did you call control.run_robot()?"

        assert seconds > 0

        if (autonomous is None) == (opmode is None):
            raise ValueError("Specify exactly one of autonomous or opmode")

        if opmode is not None:
            for option in DriverStationSim.get_opmode_options():
                if (
                    option.name == opmode.name
                    and opmode_get_robot_mode(option.id).value == opmode.mode.value
                ):
                    opmode_id = option.id
                    break
            else:
                raise ValueError(
                    f"OpMode {opmode.name!r} ({opmode.mode.name}) is not published by the running robot"
                )
            DriverStationSim.set_robot_mode(opmode.mode)
            DriverStationSim.set_opmode(opmode_id)
        else:
            DriverStationSim.set_robot_mode(
                RobotMode.AUTONOMOUS if autonomous else RobotMode.TELEOPERATED
            )
        DriverStationSim.set_ds_attached(True)
        DriverStationSim.set_enabled(enabled)

        tm = 0.0

        while tm < seconds + 0.01:
            DriverStationSim.notify_new_data()
            step_timing(0.2)
            if assert_alive:
                assert self.robot_is_alive
            tm += 0.2

        return tm
