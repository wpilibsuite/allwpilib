import pytest

from wpilib import DifferentialDrive, MecanumDrive, MotorSafety
from wpilib.simulation import DriverStationSim


@pytest.mark.parametrize(
    ("drive_type", "motor_count"), [(DifferentialDrive, 2), (MecanumDrive, 4)]
)
def test_motor_safety_lifetime(wpilib_state, drive_type, motor_count):
    DriverStationSim.reset_data()
    DriverStationSim.set_ds_attached(True)
    DriverStationSim.set_enabled(True)
    DriverStationSim.notify_new_data()
    DriverStationSim.set_send_error(False)
    try:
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
    finally:
        DriverStationSim.set_send_error(True)
        DriverStationSim.reset_data()
        DriverStationSim.notify_new_data()
