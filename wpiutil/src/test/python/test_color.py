import struct

import pytest

from wpiutil import Color, Color8Bit, wpistruct


@pytest.mark.parametrize(
    "color, data",
    [
        (Color(0.125, 0.5, 0.875), struct.pack("<ddd", 0.125, 0.5, 0.875)),
        (Color8Bit(0, 128, 255), b"\x00\x80\xff"),
    ],
)
def test_color_struct(color, data):
    assert wpistruct.pack(color) == data
    assert wpistruct.unpack(type(color), data) == color
