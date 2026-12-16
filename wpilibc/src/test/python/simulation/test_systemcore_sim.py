from wpilib import CANBusMode, CANPort, RobotController
from wpilib.simulation import SystemcoreSim


def test_can_bus_mode():
    SystemcoreSim.reset_data()
    assert RobotController.get_can_bus_mode(CANPort.CAN_S1) == CANBusMode.CLASSIC

    RobotController.set_can_bus_mode(CANPort.CAN_S1, CANBusMode.FD_5M)
    assert SystemcoreSim.get_can_bus_mode(CANPort.CAN_S1) == CANBusMode.FD_5M
    assert RobotController.get_can_bus_mode(CANPort.CAN_S0) == CANBusMode.CLASSIC

    SystemcoreSim.set_can_bus_mode(CANPort.CAN_S1, CANBusMode.OTHER)
    assert RobotController.get_can_bus_mode(CANPort.CAN_S1) == CANBusMode.OTHER
    assert SystemcoreSim.get_can_bus_mode(CANPort.CAN_D0) == CANBusMode.UNKNOWN
