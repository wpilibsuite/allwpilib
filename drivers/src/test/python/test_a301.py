import pytest
import wpilib
import wpilib_drivers


def test_a301_error_codes():
    assert wpilib_drivers.A301Error.SUCCESS.value == 0
    assert wpilib_drivers.A301Error.GENERAL_ERROR.value == 1


def test_a301_data_repr():
    version = wpilib_drivers.A301.FirmwareVersion()
    version.major, version.minor, version.patch, version.prerelease = 27, 1, 42, 3
    assert repr(version) == (
        "A301.FirmwareVersion(major=27, minor=1, patch=42, prerelease=3)"
    )

    faults = wpilib_drivers.A301.Faults(0x101)
    assert repr(faults) == (
        "A301.Faults(other=True, motor_type=False, sensor=False, can=False, "
        "temperature=False, gate_driver=False, esc_eeprom=False, firmware=False, "
        "motor_startup=True, raw_bits=257)"
    )
    warnings = wpilib_drivers.A301.Warnings(0x201)
    assert repr(warnings) == (
        "A301.Warnings(brownout=True, overcurrent=False, esc_eeprom=False, "
        "ext_eeprom=False, sensor=False, stall=False, has_reset=False, other=False, "
        "overvoltage=False, motor_loop_speed=True, raw_bits=513)"
    )


def test_a301_signal_repr():
    motor = wpilib_drivers.A301(wpilib.CANPort.CAN_S0, 30)
    for signal, kind in [
        (motor.has_active_fault(), "BooleanStatusSignal"),
        (motor.get_bus_voltage(), "DoubleStatusSignal"),
        (motor.get_faults(), "FaultsStatusSignal"),
        (motor.get_warnings(), "WarningsStatusSignal"),
        (motor.get_gearbox_rpm(), "GearboxRPMStatusSignal"),
    ]:
        assert type(signal) is getattr(wpilib_drivers.A301, kind)
        assert type(signal) is getattr(wpilib_drivers, f"A301{kind}")
        assert repr(signal) == (
            f"A301{kind}(value={signal.get()!r}, error={signal.get_error()!r}, "
            f"timestamp={signal.get_timestamp()!r})"
        )


def test_a301_motioncore_fallback():
    motor = wpilib_drivers.A301(wpilib.CANPort.CAN_D19, 42)
    assert motor.get_bus_id() == 24
    assert motor.get_device_id() == 42


def test_a301_gearbox_ids():
    gearbox = wpilib_drivers.A301.GearboxRPM
    assert gearbox.RPM_200.value == 1
    assert gearbox.RPM_500.value == 2
    assert gearbox.RPM_1500.value == 3
    assert gearbox.RPM_5000.value == 4


def test_a301_simulated_status_periods():
    motor = wpilib_drivers.A301(wpilib.CANPort.CAN_S0)
    motor.bus_voltage_period_ms(0)
    assert motor.get_applied_output_period_ms() == 0
    assert motor.reset_safe_parameters() == wpilib_drivers.A301Error.SUCCESS
    assert motor.get_bus_voltage_period_ms() == 10
    motor.faults_period_ms(75)
    assert motor.get_warnings_period_ms() == 75
    assert motor.complete_factory_reset() == wpilib_drivers.A301Error.SUCCESS
    assert motor.get_faults_period_ms() == 50


def test_a301_high_level_api():
    a301 = wpilib_drivers.A301(wpilib.CANPort.CAN_S0, 31)

    assert a301.get_bus_id() == 0
    assert a301.get_device_id() == 31
    assert not a301.is_connected()

    a301.set_throttle(0.25)
    assert a301.get_throttle() == pytest.approx(0.25)
    a301.set_voltage(6.0)
    assert a301.get_throttle() == pytest.approx(0.5)

    assert a301.set_velocity(125.0) == wpilib_drivers.A301Error.SUCCESS
    assert a301.set_relative_position(3.0) == wpilib_drivers.A301Error.SUCCESS
    assert (
        a301.set_relative_position_with_speed(3.0, 50.0)
        == wpilib_drivers.A301Error.SUCCESS
    )
    assert a301.set_absolute_position(0.25) == wpilib_drivers.A301Error.SUCCESS
    assert (
        a301.set_absolute_position_with_speed(0.25, 50.0)
        == wpilib_drivers.A301Error.SUCCESS
    )
    assert a301.set_current(10.0) == wpilib_drivers.A301Error.SUCCESS
    assert a301.set_relative_encoder_position(2.0) == wpilib_drivers.A301Error.SUCCESS
    assert a301.set_absolute_encoder_position(0.1) == wpilib_drivers.A301Error.SUCCESS
    assert (
        a301.set_idle_mode(wpilib_drivers.A301.IdleMode.BRAKE)
        == wpilib_drivers.A301Error.SUCCESS
    )
    assert (
        a301.enable_absolute_position_continuous_input()
        == wpilib_drivers.A301Error.SUCCESS
    )
    assert (
        a301.disable_absolute_position_continuous_input()
        == wpilib_drivers.A301Error.SUCCESS
    )
    assert a301.clear_faults() == wpilib_drivers.A301Error.SUCCESS

    a301.set_inverted(True)
    assert a301.get_throttle() == pytest.approx(0.5)
    assert (
        a301.set_absolute_encoder_range_offset(0.25) == wpilib_drivers.A301Error.SUCCESS
    )
    assert (
        a301.set_absolute_encoder_range_offset(0.75)
        == wpilib_drivers.A301Error.PARAM_INVALID
    )

    voltage = a301.get_bus_voltage()
    assert not voltage.is_valid()
    assert voltage.get_error() == wpilib_drivers.A301Error.TIMEOUT
    assert voltage.get(-1.0) == -1.0

    a301.stop_motor()
    assert a301.get_throttle() == pytest.approx(0.0)
