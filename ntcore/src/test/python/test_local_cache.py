import time

import pytest


def wait_for(condition):
    deadline = time.monotonic() + 5
    while not condition() and time.monotonic() < deadline:
        time.sleep(0.01)
    assert condition()


@pytest.mark.parametrize(
    "remove_property", [False, True], ids=["set_cached", "delete_property"]
)
def test_removing_cached_property_restores_local_cache(nt_live, remove_property):
    server, client = (peer._impl for peer in nt_live)
    topic = server.get_integer_topic("/cache/value")
    remote = client.get_integer_topic("/cache/value")
    with topic.publish_ex("int", {"cached": False}) as pub, remote.subscribe(-1) as sub:
        wait_for(lambda: remote.get_property("cached") is False)
        assert not remote.is_cached()

        if remove_property:
            topic.delete_property("cached")
        else:
            topic.set_cached(True)
        server.flush()
        wait_for(lambda: remote.get_property("cached") is None)
        assert remote.is_cached()

        pub.set(42)
        server.flush()
        wait_for(lambda: sub.get() == 42)
