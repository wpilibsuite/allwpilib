import pytest

from wpilib import AnalogInput, AnalogPotentiometer
from wpilib.simulation import AnalogInputSim, SystemcoreSim


def reset_analog_potentiometer_test_data(channel):
    SystemcoreSim.reset_data()
    AnalogInputSim(channel).reset_data()


def test_initialize_with_analog_input(wpilib_state):
    reset_analog_potentiometer_test_data(0)

    ai = AnalogInput(0)
    pot = AnalogPotentiometer(ai)
    sim = AnalogInputSim(ai)

    sim.set_voltage(2.8)
    assert pot.get() == pytest.approx(2.8 / 3.3)


def test_initialize_with_analog_input_and_scale(wpilib_state):
    reset_analog_potentiometer_test_data(0)

    ai = AnalogInput(0)
    pot = AnalogPotentiometer(ai, 270.0)
    sim = AnalogInputSim(ai)

    sim.set_voltage(3.3)
    assert pot.get() == pytest.approx(270.0)

    sim.set_voltage(2.5)
    assert pot.get() == pytest.approx((2.5 / 3.3) * 270.0)

    sim.set_voltage(0.0)
    assert pot.get() == pytest.approx(0.0)


def test_initialize_with_channel(wpilib_state):
    reset_analog_potentiometer_test_data(1)

    pot = AnalogPotentiometer(1)
    sim = AnalogInputSim(1)

    sim.set_voltage(3.3)
    assert pot.get() == pytest.approx(1.0)


def test_initialize_with_channel_and_scale(wpilib_state):
    reset_analog_potentiometer_test_data(1)

    pot = AnalogPotentiometer(1, 180.0)
    sim = AnalogInputSim(1)

    sim.set_voltage(3.3)
    assert pot.get() == pytest.approx(180.0)

    sim.set_voltage(0.0)
    assert pot.get() == pytest.approx(0.0)


def test_with_modified_battery_voltage(wpilib_state):
    reset_analog_potentiometer_test_data(1)

    pot = AnalogPotentiometer(1, 180.0, 90.0)
    sim = AnalogInputSim(1)

    # Test at 3.3 V
    sim.set_voltage(3.3)
    assert pot.get() == pytest.approx(270.0)

    sim.set_voltage(0.0)
    assert pot.get() == pytest.approx(90.0)

    # Simulate lower battery voltage
    SystemcoreSim.set_user_voltage_3v3(2.5)

    sim.set_voltage(2.5)
    assert pot.get() == pytest.approx(270.0)

    sim.set_voltage(2.0)
    assert pot.get() == pytest.approx(234.0)

    sim.set_voltage(0.0)
    assert pot.get() == pytest.approx(90.0)
