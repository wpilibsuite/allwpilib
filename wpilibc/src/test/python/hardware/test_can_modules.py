import pytest

from wpilib import CANPort, PneumaticHub, PneumaticsControlModule, PowerDistribution
from wpilib.simulation import CTREPCMSim, PowerDistributionSim, REVPHSim


@pytest.mark.parametrize(
    "module,sim", [(PneumaticHub, REVPHSim), (PneumaticsControlModule, CTREPCMSim)]
)
def test_pneumatics_buses(wpilib_state, module, sim):
    first = module(CANPort.CAN_S0, 1)
    second = module(CANPort.CAN_S1, 1)
    sim(first).set_compressor_on(False)
    sim(CANPort.CAN_S1, 1).set_compressor_on(True)
    assert not first.get_compressor()
    assert second.get_compressor()


def test_power_distribution_buses(wpilib_state):
    first = PowerDistribution(CANPort.CAN_S0, 1, PowerDistribution.ModuleType.REV)
    second = PowerDistribution(CANPort.CAN_S1, 1, PowerDistribution.ModuleType.REV)
    PowerDistributionSim(first).set_voltage(11.0)
    PowerDistributionSim(CANPort.CAN_S1, 1).set_voltage(12.0)
    assert first.get_voltage() == 11.0
    assert second.get_voltage() == 12.0
