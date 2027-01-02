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
    EventFlags,
    MultiSubscriber,
    NetworkTableInstance,
    NetworkTableListenerPoller,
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


@pytest.mark.parametrize("multiple_events", [False, True])
def test_short_lived_topic_during_replay(nt_live, multiple_events):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        sub = stack.enter_context(MultiSubscriber(client, ["/short/"]))
        poller = stack.enter_context(NetworkTableListenerPoller(client))
        poller.add_listener(sub, EventFlags.PUBLISH | EventFlags.UNPUBLISH)
        marker = stack.enter_context(server.get_integer_topic("/short/ready").publish())
        ready = stack.enter_context(
            client.get_integer_topic("/short/ready").subscribe(
                0, PubSubOptions(hidden=True)
            )
        )
        marker.set(1)
        server.flush()
        wait_for(ready, 1)

        stack.enter_context(
            server.get_integer_topic("/short/large").publish_ex(
                "int", {"description": "x" * 1_100_000}
            )
        )
        if multiple_events:
            props = {"description": "x" * 900_000, "cached": False}
            other = stack.enter_context(
                server.get_raw_topic("/short/other").publish_ex("raw", props)
            )
            received = stack.enter_context(
                client.get_raw_topic("/short/other").subscribe(
                    "raw", b"", PubSubOptions(hidden=True)
                )
            )
            topic = server.get_raw_topic("/short/pulse")
            with topic.publish_ex("raw", props) as pulse:
                pulse.set(b"a" * 950_000)
                other.set(b"b" * 950_000)
        else:
            with server.get_integer_topic("/short/pulse").publish() as pulse:
                pulse.set(7)
        marker.set(2)
        server.flush()
        wait_for(ready, 2)
        if multiple_events:
            deadline = time.monotonic() + 5
            while not (values := received.read_queue()) and time.monotonic() < deadline:
                time.sleep(0.01)
            assert [event.value for event in values] == [b"b" * 950_000]
        events = [e for e in poller.read_queue() if e.data.name == "/short/pulse"]
        assert len(events) == 2
        assert events[0].is_(EventFlags.PUBLISH)
        assert events[1].is_(EventFlags.UNPUBLISH)


@pytest.mark.parametrize("cached", [False, True])
def test_unpublish_after_one_shot_event_during_subscription(nt_live, cached):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        marker = stack.enter_context(
            server.get_integer_topic("/events/ready").publish()
        )
        ready = stack.enter_context(
            client.get_integer_topic("/events/ready").subscribe(
                0, PubSubOptions(hidden=True)
            )
        )
        stack.enter_context(
            server.get_integer_topic("/events/large").publish_ex(
                "int", {"description": "x" * 1_100_000}
            )
        )
        topic = server.get_integer_topic("/events/pulse")
        sub = stack.enter_context(
            client.get_integer_topic("/events/pulse").subscribe(
                0, PubSubOptions(hidden=True, send_all=True)
            )
        )
        props = {"description": "x" * 1_900_000, "cached": cached}
        with topic.publish_ex("int", props) as pulse:
            marker.set(1)
            # The event topic already exists when the prefix is subscribed.
            stack.enter_context(
                MultiSubscriber(client, ["/events/"], PubSubOptions(send_all=True))
            )
            server.flush()
            wait_for(ready, 1)
            pulse.set(42)
        marker.set(2)
        server.flush()
        wait_for(ready, 2)
        assert [entry.value for entry in sub.read_queue()] == [42]
        assert not sub.exists()
        assert client.is_connected()


def test_unpublish_large_event_with_long_topic_name(nt_live):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        marker = stack.enter_context(
            server.get_integer_topic("/events/ready").publish()
        )
        ready = stack.enter_context(
            client.get_integer_topic("/events/ready").subscribe(
                0, PubSubOptions(hidden=True)
            )
        )
        stack.enter_context(
            server.get_integer_topic("/events/large").publish_ex(
                "int", {"description": "x" * 900_000}
            )
        )
        name = "/events/" + "x" * 10_000
        topic = server.get_raw_topic(name)
        sub = stack.enter_context(
            client.get_raw_topic(name).subscribe(
                "raw", b"", PubSubOptions(hidden=True, send_all=True)
            )
        )
        props = {"description": "x" * 2_086_000, "cached": False}
        data = b"a" * 2_096_800
        with topic.publish_ex("raw", props) as pulse:
            marker.set(1)
            stack.enter_context(
                MultiSubscriber(client, ["/events/"], PubSubOptions(send_all=True))
            )
            server.flush()
            wait_for(ready, 1)
            pulse.set(data)
        marker.set(2)
        server.flush()
        wait_for(ready, 2)
        assert [entry.value for entry in sub.read_queue()] == [data]
        assert not sub.exists()
        assert client.is_connected()


@pytest.mark.parametrize(
    "scenario", ["live", "cached", "send_all", "unpublish", "clear_cache"]
)
def test_near_limit_snapshot_with_live_value(nt_live, scenario):
    server, client = (peer._impl for peer in nt_live)
    send_all = scenario in ("send_all", "unpublish", "clear_cache")
    with ExitStack() as stack:
        name = "/heartbeat/"
        initial = stack.enter_context(
            server.get_raw_topic(name + "initial").publish("raw")
        )
        live = stack.enter_context(server.get_raw_topic(name + "live").publish("raw"))
        first = stack.enter_context(
            client.get_raw_topic(name + "initial").subscribe(
                "raw", b"", PubSubOptions(hidden=True)
            )
        )
        second = stack.enter_context(
            client.get_raw_topic(name + "live").subscribe(
                "raw", b"", PubSubOptions(hidden=True, send_all=send_all)
            )
        )
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(-1))
        snapshot = b"a" * 2_096_800
        update = b"b" * 2_096_800
        initial.set(snapshot)
        marker.set(1)
        server.flush()
        wait_for(ready, 1)
        if scenario != "live":
            live.set(snapshot if send_all else update)
            marker.set(2)
            server.flush()
            wait_for(ready, 2)
        with MultiSubscriber(client, [name], PubSubOptions(send_all=send_all)):
            if send_all:
                # Confirm the server processed the subscription before we
                # overwrite the second topic's cached value.
                ack = stack.enter_context(server.get_integer_topic("/ack").subscribe(0))
                trigger = stack.enter_context(
                    client.get_integer_topic("/ack").publish()
                )
                trigger.set(1)
                client.flush()
                wait_for(ack, 1)
            if scenario != "cached":
                live.set(update)
                if scenario == "unpublish":
                    live.close()
                elif scenario == "clear_cache":
                    server.get_raw_topic(name + "live").set_cached(False)
                server.flush()
            wait_for(first, snapshot)
            if send_all:
                values = []
                deadline = time.monotonic() + 5
                topic = client.get_raw_topic(name + "live")

                def lifecycle_pending():
                    return (scenario == "clear_cache" and topic.is_cached()) or (
                        scenario == "unpublish" and topic.exists()
                    )

                while (
                    len(values) < 2 or lifecycle_pending()
                ) and time.monotonic() < deadline:
                    time.sleep(0.01)
                    values.extend(event.value for event in second.read_queue())
                assert values == [snapshot, update]
                assert not lifecycle_pending()
            if scenario not in ("unpublish", "clear_cache"):
                wait_for(second, update)
            assert client.is_connected()


def test_older_copublisher_during_large_snapshot(nt_live):
    nt_server, nt_client = nt_live
    server, client = nt_server._impl, nt_client._impl
    with ExitStack() as stack:
        publisher = NetworkTableInstance.create()
        stack.callback(NetworkTableInstance.destroy, publisher)
        publisher.start_client("older-publisher")
        publisher.set_server("127.0.0.1", nt_server.port)
        initial = stack.enter_context(
            server.get_raw_topic("/older/initial").publish("raw")
        )
        live = stack.enter_context(server.get_raw_topic("/older/live").publish("raw"))
        first = stack.enter_context(
            client.get_raw_topic("/older/initial").subscribe(
                "raw", b"", PubSubOptions(hidden=True)
            )
        )
        second = stack.enter_context(
            client.get_raw_topic("/older/live").subscribe(
                "raw", b"", PubSubOptions(hidden=True, send_all=True)
            )
        )
        cached = stack.enter_context(
            server.get_raw_topic("/older/live").subscribe("raw", b"")
        )
        older = stack.enter_context(
            publisher.get_raw_topic("/older/live").publish("raw")
        )
        ack = stack.enter_context(publisher.get_integer_topic("/ack").publish())
        received_ack = stack.enter_context(
            server.get_integer_topic("/ack").subscribe(0)
        )
        ack.set(1)
        publisher.flush()
        wait_for(received_ack, 1)

        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(0))
        snapshot = b"a" * 2_096_800
        snapshot_time = 1 << 60
        initial.set(snapshot, snapshot_time)
        live.set(snapshot, snapshot_time)
        marker.set(1)
        server.flush()
        wait_for(ready, 1)
        with MultiSubscriber(client, ["/older/"], PubSubOptions(send_all=True)):
            older.set(b"older", snapshot_time - 10_000_000_000)
            ack.set(2)
            publisher.flush()
            wait_for(received_ack, 2)
            wait_for(first, snapshot)
            # The older event must leave the cached value unchanged.
            assert cached.get() == snapshot
            update = b"next"
            live.set(update, snapshot_time + 10_000_000_000)
            server.flush()
            wait_for(second, update)
            assert client.is_connected()
            assert publisher.is_connected()


@pytest.mark.parametrize("uncached", [False, True])
def test_large_announcements_with_live_value(nt_live, uncached):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        publishers = []
        subs = []
        for i, size in enumerate((900_000, 1_900_000)):
            name = f"/large/{i}"
            topic = server.get_raw_topic(name)
            properties = {"description": "x" * size}
            if uncached and i == 1:
                properties["cached"] = False
            publishers.append(stack.enter_context(topic.publish_ex("raw", properties)))
            subs.append(
                stack.enter_context(
                    client.get_raw_topic(name).subscribe(
                        "raw", b"", PubSubOptions(hidden=True)
                    )
                )
            )
        with MultiSubscriber(client, ["/large/"]):
            data = b"x" * 1_600_000
            if uncached:
                # Wait for the subscription before publishing the one-shot event.
                publishers[0].set(b"ready")
                server.flush()
                wait_for(subs[0], b"ready")
                publishers[1].set(data)
                server.flush()
                # Keep sending unrelated values while the event and the client's
                # new publish both need to make progress.
                result = stack.enter_context(
                    server.get_integer_topic("/result").subscribe(0)
                )
                reply = stack.enter_context(
                    client.get_integer_topic("/result").publish()
                )
                reply.set(1)
                client.flush()
                events = []
                deadline = time.monotonic() + 5
                tick = 0
                while (not events or result.get() != 1) and time.monotonic() < deadline:
                    tick += 1
                    publishers[0].set(str(tick).encode())
                    server.flush()
                    time.sleep(0.01)
                    events.extend(subs[1].read_queue())
                assert [event.value for event in events] == [data]
                assert result.get() == 1
            else:
                publishers[0].set(data)
                publishers[1].set(b"ready")
                server.flush()
                wait_for(subs[0], data)
                wait_for(subs[1], b"ready")
            assert client.is_connected()


@pytest.mark.parametrize("send_all", [False, True])
def test_disable_caching_during_snapshot(nt_live, send_all):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        large = stack.enter_context(server.get_raw_topic("/batch/large").publish("raw"))
        remote = server.get_integer_topic("/batch/value")
        pub = stack.enter_context(remote.publish())
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(-1))
        large.set(b"x" * 1_900_000)
        pub.set(42)
        marker.set(1)
        server.flush()
        wait_for(ready, 1)

        topic = client.get_integer_topic("/batch/value")
        sub = stack.enter_context(
            topic.subscribe(0, PubSubOptions(hidden=True, send_all=send_all))
        )
        with MultiSubscriber(client, ["/batch/"], PubSubOptions(send_all=send_all)):
            # Send the cache change immediately after the subscription.
            topic.set_cached(False)
            client.flush()
            deadline = time.monotonic() + 5
            values = []
            while (not values or remote.is_cached()) and time.monotonic() < deadline:
                time.sleep(0.01)
                values.extend(sub.read_queue())
            assert not remote.is_cached()
            assert [entry.value for entry in values] == [42]


def test_cached_value_after_property_changes_during_snapshot(nt_live):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        large = stack.enter_context(server.get_raw_topic("/cache/large").publish("raw"))
        remote = server.get_integer_topic("/cache/value")
        pub = stack.enter_context(remote.publish())
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(0))
        large.set(b"x" * 1_900_000)
        pub.set(1)
        marker.set(1)
        server.flush()
        wait_for(ready, 1)

        topic = client.get_integer_topic("/cache/value")
        sub = stack.enter_context(topic.subscribe(0, PubSubOptions(hidden=True)))
        with MultiSubscriber(client, ["/cache/"]):
            topic.set_cached(False)
            client.flush()
            deadline = time.monotonic() + 5
            while remote.is_cached() and time.monotonic() < deadline:
                time.sleep(0.01)
            assert not remote.is_cached()
            pub.set(2)
            remote.set_property("cached", True)
            pub.set(3)
            server.flush()
            wait_for(sub, 3)
            assert topic.is_cached()
            assert client.is_connected()


@pytest.mark.parametrize("period", [0.1, 5.0])
def test_loopback_initial_values_ignore_periodic_deadline(nt_live, period):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(0))
        # Both topics use the same transmission period so the first queued
        # snapshot can leave a future deadline for the next one.
        for i in (1, 2):
            prefix = f"/replay/{i}/"
            large = stack.enter_context(
                server.get_raw_topic(prefix + "large").publish("raw")
            )
            remote = server.get_integer_topic(prefix + "value")
            pub = stack.enter_context(remote.publish())
            large.set(b"x" * 1_900_000)
            pub.set(i)
            marker.set(i)
            server.flush()
            wait_for(ready, i)
            topic = client.get_integer_topic(prefix + "value")
            sub = stack.enter_context(
                topic.subscribe(
                    0, PubSubOptions(hidden=True, send_all=True, periodic=period)
                )
            )
            stack.enter_context(
                MultiSubscriber(
                    client, [prefix], PubSubOptions(send_all=True, periodic=period)
                )
            )
            topic.set_cached(False)
            client.flush()
            values = []
            deadline = time.monotonic() + 5
            while (not values or remote.is_cached()) and time.monotonic() < deadline:
                time.sleep(0.01)
                values.extend(sub.read_queue())
            assert not remote.is_cached()
            assert [value.value for value in values] == [i]
            assert client.is_connected()


@pytest.mark.parametrize("initially_cached", [False, True])
def test_send_all_across_cache_change(nt_live, initially_cached):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        marker = stack.enter_context(server.get_integer_topic("/cache/ready").publish())
        ready = stack.enter_context(
            client.get_integer_topic("/cache/ready").subscribe(
                -1, PubSubOptions(hidden=True)
            )
        )
        topic = server.get_integer_topic("/cache/events")
        pub = stack.enter_context(
            topic.publish_ex(
                "int", {"description": "x" * 1_900_000, "cached": initially_cached}
            )
        )
        sub = stack.enter_context(
            client.get_integer_topic("/cache/events").subscribe(
                0, PubSubOptions(hidden=True, send_all=True)
            )
        )
        with MultiSubscriber(client, ["/cache/"], PubSubOptions(send_all=True)):
            marker.set(1)
            server.flush()
            wait_for(ready, 1)
            pub.set(1)
            if not initially_cached:
                topic.set_property("cached", True)
            pub.set(2)
            pub.set(3)
            server.flush()
            wait_for(sub, 3)
            assert [event.value for event in sub.read_queue()] == [1, 2, 3]


@pytest.mark.parametrize("mixed_periods", [False, True])
def test_compact_integer_array_snapshot(nt_live, mixed_periods):
    server, client = (peer._impl for peer in nt_live)

    with ExitStack() as stack:
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(-1))
        subs = []
        for i in range(3):
            name = f"/arrays/{i}"
            pub = stack.enter_context(server.get_integer_array_topic(name).publish())
            pub.set([i] * 200_000)
            marker.set(i)
            server.flush()
            wait_for(ready, i)
            topic = client.get_integer_array_topic(name)
            subs.append(
                stack.enter_context(topic.subscribe([], PubSubOptions(hidden=True)))
            )

        if mixed_periods:
            for i, period in enumerate((1.0, 2.0, 0.02)):
                stack.enter_context(
                    MultiSubscriber(
                        client, [f"/arrays/{i}"], PubSubOptions(periodic=period)
                    )
                )
        else:
            stack.enter_context(MultiSubscriber(client, ["/arrays/"]))
        for i, sub in enumerate(subs):
            wait_for(sub, [i] * 200_000)


@pytest.mark.parametrize("count, period", [(3, 0.1), (9, 0.2)])
def test_co_publisher_during_large_snapshot(nt_live, count, period):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(-1))
        publishers = []
        receivers = []
        for i in range(count):
            name = f"/shared/{i}"
            topic = server.get_raw_topic(name)
            pub = stack.enter_context(topic.publish("raw"))
            receivers.append(stack.enter_context(topic.subscribe("raw", b"")))
            publishers.append(
                stack.enter_context(client.get_raw_topic(name).publish("raw"))
            )
            pub.set(bytes([i]) * 1_500_000)
            marker.set(i)
            server.flush()
            wait_for(ready, i)

        first = stack.enter_context(
            client.get_raw_topic("/shared/0").subscribe(
                "raw", b"", PubSubOptions(hidden=True, disable_local=True)
            )
        )
        with MultiSubscriber(client, ["/shared/"], PubSubOptions(periodic=period)):
            for pub in publishers[1:]:
                pub.set(b"new")
            client.flush()
            wait_for(first, bytes(1_500_000))
            for receiver in receivers[1:]:
                wait_for(receiver, b"new")
            # Reads must restart when the deferred writes have drained.
            publishers[0].set(b"next")
            client.flush()
            wait_for(receivers[0], b"next")
            assert client.is_connected()


def test_co_publisher_keeps_remote_topic_after_unpublish(nt_live):
    server, client = (peer._impl for peer in nt_live)
    with ExitStack() as stack:
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(-1))
        for i in range(2):
            stack.enter_context(
                server.get_integer_topic(f"/shared/{i}").publish_ex(
                    "int", {"description": "x" * 1_500_000}
                )
            )
        remote = server.get_integer_topic("/shared/topic")
        stack.enter_context(remote.publish_ex("int", {"retained": True}))
        received = stack.enter_context(remote.subscribe(0))
        marker.set(1)
        server.flush()
        wait_for(ready, 1)

        topic = client.get_integer_topic("/shared/topic")
        with MultiSubscriber(client, ["/shared/"]):
            with topic.publish() as pub:
                pub.set(42)
                client.flush()
                wait_for(received, 42)
                marker.set(2)
                server.flush()
                wait_for(ready, 2)
                assert topic.is_retained()
            assert topic.exists()
            assert topic.is_retained()


@pytest.mark.parametrize("sizes", [[1024 * 1024] * 8, [1_200_000, 900_000, 1_900_000]])
def test_send_all_after_large_snapshot(nt_live, sizes):
    server, client = (peer._impl for peer in nt_live)

    with ExitStack() as stack:
        # Wait for each publish to drain from the local queue before the next.
        marker = stack.enter_context(server.get_integer_topic("/ready").publish())
        ready = stack.enter_context(client.get_integer_topic("/ready").subscribe(-1))
        for i, size in enumerate(sizes):
            topic = server.get_raw_topic(f"/snapshot/{i}")
            pub = stack.enter_context(topic.publish("raw"))
            pub.set(bytes([i]) * size)
            marker.set(i)
            server.flush()
            wait_for(ready, i)

        # Both endpoints publish to this topic while the snapshot is pending.
        shared = "/snapshot/shared"
        server_topic = server.get_integer_topic(shared)
        server_pub = stack.enter_context(server_topic.publish())
        server_sub = stack.enter_context(server_topic.subscribe(0))
        server_pub.set(1)
        client_topic = client.get_integer_topic(shared)
        client_pub = stack.enter_context(client_topic.publish())
        remote = stack.enter_context(
            client_topic.subscribe(
                0,
                PubSubOptions(
                    hidden=True, send_all=True, disable_local=True, keep_duplicates=True
                ),
            )
        )

        name = "/snapshot/counter"
        counter = stack.enter_context(server.get_integer_topic(name).publish())
        counter.set(1)
        marker.set(len(sizes))
        server.flush()
        wait_for(ready, len(sizes))

        # Only the prefix subscription should request data over the wire.
        sub = stack.enter_context(
            client.get_integer_topic(name).subscribe(
                0, PubSubOptions(hidden=True, send_all=True)
            )
        )
        with MultiSubscriber(client, ["/snapshot/"], PubSubOptions(send_all=True)):
            client_pub.set(2)
            client.flush()
            wait_for(server_sub, 2)
            wait_for(sub, 1)
            server_pub.set(3)
            counter.set(2)
            counter.set(3)
            server.flush()
            wait_for(sub, 3)
            assert [update.value for update in sub.read_queue()] == [1, 2, 3]
            wait_for(remote, 3)
            # The earlier snapshot may be older than our local write. Only
            # the server's values should ever appear as remote updates.
            assert [update.value for update in remote.read_queue()] in ([1, 3], [3])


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
