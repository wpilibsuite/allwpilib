#
# These tests stand up a separate client and server instance of
# networktables and tests the 'real' user API to ensure that it
# works correctly
#

import logging
import time
from contextlib import ExitStack

import pytest

from ntcore import (
    MultiSubscriber,
    NetworkTableInstance,
    PubSubOptions,
)

logger = logging.getLogger("test")


# test defaults
def doc(nt):
    t = nt.get_table("nope")

    assert t.get_boolean("b", None) is None
    assert t.get_number("n", None) is None
    assert t.get_string("s", None) is None
    assert t.get_boolean_array("ba", None) is None
    assert t.get_number_array("na", None) is None
    assert t.get_string_array("sa", None) is None
    assert t.get_value("v", None) is None

    assert t.get_boolean("b", True) is True
    assert t.get_number("n", 1) == 1
    assert t.get_string("s", "sss") == "sss"
    assert t.get_boolean_array("ba", (True,)) == (True,)
    assert t.get_number_array("na", (1,)) == (1,)
    assert t.get_string_array("sa", ("ss",)) == ("ss",)
    assert t.get_value("v", "vvv") == "vvv"


def do(nt1, nt2, t):
    t1 = nt1.get_table(t)
    with nt2.expect_changes(8):
        t1.put_boolean("bool", True)
        t1.put_number("number1", 1)
        t1.put_number("number2", 1.5)
        t1.put_string("string", "string")
        t1.put_string("unicode", "\xa9")  # copyright symbol
        t1.put_boolean_array("ba", (True, False))
        t1.put_number_array("na", (1, 2))
        t1.put_string_array("sa", ("s", "t"))
        logger.info("put is done")

    t2 = nt2.get_table(t)
    assert t2.get_boolean("bool", None) is True
    assert t2.get_number("number1", None) == 1
    assert t2.get_number("number2", None) == 1.5
    assert t2.get_string("string", None) == "string"
    assert t2.get_string("unicode", None) == "\xa9"  # copyright symbol
    assert t2.get_boolean_array("ba", None) == [True, False]
    assert t2.get_number_array("na", None) == [1, 2]
    assert t2.get_string_array("sa", None) == ["s", "t"]

    # Value testing
    with nt2.expect_changes(6):
        t1.put_value("v_b", False)
        t1.put_value("v_n1", 2)
        t1.put_value("v_n2", 2.5)
        t1.put_value("v_s", "ssss")
        t1.put_value("v_s2", "\xa9")

        t1.put_value("v_v", 0)

    print(t2.get_keys())
    assert t2.get_boolean("v_b", None) is False
    assert t2.get_number("v_n1", None) == 2
    assert t2.get_number("v_n2", None) == 2.5
    assert t2.get_string("v_s", None) == "ssss"
    assert t2.get_string("v_s2", None) == "\xa9"
    assert t2.get_value("v_v", None) == 0

    # Ensure that updating values work!
    with nt2.expect_changes(8):
        t1.put_boolean("bool", False)
        t1.put_number("number1", 2)
        t1.put_number("number2", 2.5)
        t1.put_string("string", "sss")
        t1.put_string("unicode", "\u2122")  # (tm)
        t1.put_boolean_array("ba", (False, True, False))
        t1.put_number_array("na", (2, 1))
        t1.put_string_array("sa", ("t", "s"))

    t2 = nt2.get_table(t)
    assert t2.get_boolean("bool", None) is False
    assert t2.get_number("number1", None) == 2
    assert t2.get_number("number2", None) == 2.5
    assert t2.get_string("string", None) == "sss"
    assert t2.get_string("unicode", None) == "\u2122"
    assert t2.get_boolean_array("ba", None) == [False, True, False]
    assert t2.get_number_array("na", None) == [2, 1]
    assert t2.get_string_array("sa", None) == ["t", "s"]


@pytest.mark.xfail(reason="ntcore is broken")
def test_basic(nt_live):
    nt_server, nt_client = nt_live

    # assert nt_server.is_server()
    # assert not nt_client.is_server()

    doc(nt_client)
    doc(nt_server)

    # server -> client
    do(nt_server, nt_client, "server2client")

    # client -> server
    do(nt_client, nt_server, "client2server")

    assert nt_client.is_connected()
    assert nt_server.is_connected()


def wait_for(sub, value):
    deadline = time.monotonic() + 5
    while sub.get() != value and time.monotonic() < deadline:
        time.sleep(0.01)
    assert sub.get() == value


@pytest.mark.parametrize("period", [0.1, 0.02])
def test_replay_large_publishers(nt_server, nt_client, period):
    server, client = nt_server._impl, nt_client._impl
    nt_server.start_test()
    with ExitStack() as stack:
        observer = NetworkTableInstance.create()
        stack.callback(NetworkTableInstance.destroy, observer)
        receivers = []
        observers = []
        for i in range(3):
            name = f"/replay/{i}"
            receivers.append(
                stack.enter_context(server.get_integer_topic(name).subscribe(-1))
            )
            observers.append(
                stack.enter_context(
                    observer.get_integer_topic(name).subscribe(
                        -1, PubSubOptions(hidden=True)
                    )
                )
            )
            topic = client.get_integer_topic(name)
            pub = stack.enter_context(
                topic.publish_ex(
                    "int",
                    {"description": "x" * 1_500_000},
                    PubSubOptions(periodic=period),
                )
            )
            pub.set(i)

        # The marker confirms the prefix subscription is active before replay.
        stack.enter_context(MultiSubscriber(observer, ["/replay/"]))
        marker = stack.enter_context(
            server.get_integer_topic("/replay/ready").publish()
        )
        ready = stack.enter_context(
            observer.get_integer_topic("/replay/ready").subscribe(
                -1, PubSubOptions(hidden=True)
            )
        )
        marker.set(1)
        observer.start_client("observer")
        observer.set_server("127.0.0.1", nt_server.port)
        wait_for(ready, 1)

        # All three publishers and their values exist before the connection.
        nt_client.start_test()
        for i, sub in enumerate(receivers):
            wait_for(sub, i)
            wait_for(observers[i], i)
        assert client.is_connected()
        assert observer.is_connected()


def test_property_after_startup_publish(nt_server, nt_client):
    server, client = nt_server._impl, nt_client._impl
    nt_server.start_test()
    with ExitStack() as stack:
        marker = stack.enter_context(client.get_integer_topic("/fast").publish())
        ready = stack.enter_context(server.get_integer_topic("/fast").subscribe(0))
        marker.set(1)
        slow = PubSubOptions(periodic=10.0)
        stack.enter_context(
            client.get_integer_topic("/first").publish_ex(
                "int", {"description": "x" * 1_500_000}, slow
            )
        )
        topic = client.get_integer_topic("/second")
        remote = server.get_integer_topic("/second")
        sub = stack.enter_context(remote.subscribe(0))
        with topic.publish(slow) as pub:
            pub.set(7)
            nt_client.start_test()
            wait_for(ready, 1)
            topic.set_retained(True)
            client.flush()
            wait_for(sub, 7)
        marker.set(2)
        client.flush()
        wait_for(ready, 2)
        assert remote.is_retained()
        assert sub.get() == 7


# def test_reconnect(nt_live):

#     nt_server, nt_client = nt_live

#     with nt_server.expect_changes(1):
#         ct = nt_client.get_table("t")
#         ct.put_boolean("foo", True)

#     st = nt_server.get_table("t")
#     assert st.get_boolean("foo", None) is True

#     # Client disconnect testing
#     nt_client.shutdown()

#     logger.info("Shutdown the client")

#     with nt_client.expect_changes(1):
#         nt_client.start_test()
#         ct = nt_client.get_table("t")

#     assert ct.get_boolean("foo", None) is True

#     # Server disconnect testing
#     nt_server.shutdown()
#     logger.info("Shutdown the server")

#     # synchronization change: if the client doesn't touch the entry locally,
#     # then it won't get transferred back to the server on reconnect. Touch
#     # it here to ensure that it comes back
#     ct.put_boolean("foo", True)

#     with nt_server.expect_changes(1):
#         nt_server.start_test()

#     st = nt_server.get_table("t")
#     assert st.get_boolean("foo", None) is True
