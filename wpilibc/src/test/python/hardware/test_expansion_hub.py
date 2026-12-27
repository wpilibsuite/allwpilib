import gc

import pytest

from wpilib import (
    ExpansionHub,
    ExpansionHubCRServo,
    ExpansionHubMotor,
    ExpansionHubServo,
)


@pytest.mark.parametrize(
    "factory, device_type",
    [
        (ExpansionHub.make_servo, ExpansionHubServo),
        (ExpansionHub.make_cr_servo, ExpansionHubCRServo),
        (ExpansionHub.make_motor, ExpansionHubMotor),
    ],
)
def test_expansion_hub_factory(wpilib_state, factory, device_type):
    hub = ExpansionHub(0)
    device = factory(hub, channel=0)
    assert isinstance(device, device_type)

    # Releasing the Python object should free the channel for reuse.
    del device
    gc.collect()
    assert isinstance(factory(hub, channel=0), device_type)
