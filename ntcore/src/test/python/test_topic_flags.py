# Copyright (c) FIRST and other WPILib contributors.
# Open Source Software; you can modify and/or share it under the terms of
# the WPILib BSD license file in the root directory of this project.

import time

import pytest

from ntcore import Topic


def wait_for(condition):
    deadline = time.monotonic() + 5
    while not condition() and time.monotonic() < deadline:
        time.sleep(0.01)
    assert condition()


@pytest.mark.parametrize(
    "key, default, get_flag, set_flag",
    [
        ("persistent", False, Topic.is_persistent, Topic.set_persistent),
        ("retained", False, Topic.is_retained, Topic.set_retained),
        ("cached", True, Topic.is_cached, Topic.set_cached),
    ],
)
@pytest.mark.parametrize("delete", [False, True], ids=["setter", "delete_property"])
def test_removing_property_restores_default_flag(
    nt_live, key, default, get_flag, set_flag, delete
):
    server, client = (peer._impl for peer in nt_live)
    topic = server.get_integer_topic("/flags/value")
    remote = client.get_integer_topic("/flags/value")
    initial = not default
    with topic.publish_ex("int", {key: initial}) as pub, remote.subscribe(-1) as sub:
        wait_for(lambda: remote.get_property(key) is initial)
        assert get_flag(remote) is initial

        if delete:
            topic.delete_property(key)
        else:
            set_flag(topic, default)
        server.flush()
        wait_for(lambda: remote.get_property(key) is None)
        assert get_flag(remote) is default

        pub.set(42)
        server.flush()
        wait_for(lambda: sub.get() == 42)
