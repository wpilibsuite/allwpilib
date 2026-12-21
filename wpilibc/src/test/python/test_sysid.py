from wpilib import sysid


def test_state_str() -> None:
    assert str(sysid.State.NONE) == "none"
