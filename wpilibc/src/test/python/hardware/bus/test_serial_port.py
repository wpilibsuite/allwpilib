import pytest
import wpilib


def test_invalid_settings_throw_without_device(wpilib_state):
    with pytest.raises(RuntimeError):
        wpilib.SerialPort(115200, "/dev/wpilib-missing-serial-port", 9)


def test_missing_port_stays_closed(wpilib_state):
    port = wpilib.SerialPort(115200, "/dev/wpilib-missing-serial-port")
    assert not port.is_open()
    assert port.get_bytes_received() == 0
    assert port.read(bytearray(1)) == 0
    assert port.write(b"test") == 0
