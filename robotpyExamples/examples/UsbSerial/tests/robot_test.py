from wpilib.testing.robot_tests import *


def test_serial_short_read(robot, capsysbinary):
    class SerialPort:
        def get_bytes_received(self):
            return 300

        def read(self, buffer):
            assert len(buffer) == 256
            buffer[:3] = b"abc"
            return 3

    robot._serial = SerialPort()
    robot.robot_periodic()
    assert capsysbinary.readouterr().out == b"abc"
