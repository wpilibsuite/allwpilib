import pytest

from wpilib import DifferentialDrive, MecanumDrive, MotorSafety
from wpilib.simulation import DriverStationSim


@pytest.fixture
def enabled_driver_station(wpilib_state):
    DriverStationSim.reset_data()
    DriverStationSim.set_ds_attached(True)
    DriverStationSim.set_enabled(True)
    DriverStationSim.notify_new_data()
    DriverStationSim.set_send_error(False)
    try:
        yield
    finally:
        DriverStationSim.set_send_error(True)
        DriverStationSim.reset_data()
        DriverStationSim.notify_new_data()


@pytest.mark.parametrize(
    ("drive_type", "motor_count"), [(DifferentialDrive, 2), (MecanumDrive, 4)]
)
def test_motor_safety_lifetime(enabled_driver_station, drive_type, motor_count):
    outputs = []
    drive = drive_type(*([outputs.append] * motor_count))
    assert drive.is_safety_enabled()
    drive.set_expiration(-1.0)
    drive.feed_watchdog()
    MotorSafety.check_motors()
    assert outputs == [0.0] * motor_count

    del drive
    outputs.clear()
    MotorSafety.check_motors()
    assert not outputs


def test_subclass_can_unregister_before_teardown(enabled_driver_station):
    class Motor(MotorSafety):
        def __init__(self):
            super().__init__()
            self.stops = 0
            self.set_safety_enabled(True)

        def _get_description(self):
            return "Test motor"

        def _stop_motor(self):
            self.stops += 1

        def close(self):
            self._unregister_motor_safety()

    motor = Motor()
    motor.set_expiration(-1.0)
    motor.feed()
    MotorSafety.check_motors()
    assert motor.stops == 1

    motor.close()
    motor.close()
    MotorSafety.check_motors()
    assert motor.stops == 1
