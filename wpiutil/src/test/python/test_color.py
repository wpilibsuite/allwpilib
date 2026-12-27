import struct

from wpiutil import Color, Color8Bit, wpistruct


def test_color_struct():
    color = Color(0.125, 0.5, 0.875)
    data = struct.pack("<ddd", 0.125, 0.5, 0.875)
    assert wpistruct.pack(color) == data
    assert wpistruct.unpack(Color, data) == color


def test_color8bit_struct():
    color = Color8Bit(0, 128, 255)
    data = b"\x00\x80\xff"
    assert wpistruct.pack(color) == data
    assert wpistruct.unpack(Color8Bit, data) == color
