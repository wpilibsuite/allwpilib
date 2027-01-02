import pytest

from wpilib import CANPort, PneumaticHub, PneumaticsControlModule, PowerDistribution


@pytest.mark.parametrize("module", [PneumaticHub, PneumaticsControlModule])
def test_can_pneumatics_offline(wpilib_state, module):
    device = module(CANPort.CAN_S0, 1)
    assert not device.is_connected()


@pytest.mark.parametrize(
    "kind", [PowerDistribution.ModuleType.CTRE, PowerDistribution.ModuleType.REV]
)
def test_can_power_offline(wpilib_state, kind):
    device = PowerDistribution(CANPort.CAN_S0, 1, kind)
    assert not device.is_connected()
