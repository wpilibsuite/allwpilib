import multiprocessing
import select
import socket
import struct
import time
from itertools import groupby

import pytest

from ntcore import (
    ClientOptions,
    EventFlags,
    MultiSubscriber,
    NetworkTableInstance,
    NetworkTableListenerPoller,
    PubSubOptions,
    ServerOptions,
    TimeSyncEventData,
    TimeSyncMode,
    _now,
    _set_now,
)


def test_startup_options_defaults():
    assert ClientOptions().time_sync_mode == TimeSyncMode.AUTO
    assert not ClientOptions().time_sync_only
    options = ServerOptions()
    assert options.persist_filename == "networktables.json"
    assert options.listen_address == ""
    assert options.mdns_service == ""
    assert options.port == NetworkTableInstance.DEFAULT_PORT
    assert not options.disable_udp_time_sync

    options = ServerOptions(mdns_service="robot", disable_udp_time_sync=True)
    assert options.mdns_service == "robot"
    assert options.disable_udp_time_sync


@pytest.fixture
def server_options(tmp_path):
    return ServerOptions(
        persist_filename=str(tmp_path / "nt.json"), listen_address="127.0.0.1"
    )


@pytest.mark.parametrize("udp_mode", ["enabled", "disabled", "occupied", "websocket"])
def test_server_client_protocol_version_and_value_timestamps(server_options, udp_mode):
    udp_available = udp_mode == "enabled"
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    occupied = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        port = 10033
        if udp_mode == "occupied":
            occupied.bind(("127.0.0.1", 0))
            port = occupied.getsockname()[1]
        server_options.listen_address = " 127.0.0.1 "
        server_options.port = port
        server_options.disable_udp_time_sync = udp_mode == "disabled"
        server.start_server(server_options)
        client.set_server("127.0.0.1", port)
        if udp_mode == "websocket":
            client.start_client(
                "timesync-test", ClientOptions(time_sync_mode=TimeSyncMode.WEBSOCKET)
            )
        else:
            client.start_client("timesync-test")
        deadline = time.monotonic() + 5
        while (
            not server.get_connections() or not client.is_connected()
        ) and time.monotonic() < deadline:
            time.sleep(0.05)
        server_connections = server.get_connections()
        client_connections = client.get_connections()
        assert len(server_connections) == 1
        assert len(client_connections) == 1
        if udp_mode == "disabled":
            occupied.bind(("127.0.0.1", port))
        assert server_connections[0].protocol_version == 0x0402
        assert client_connections[0].protocol_version == 0x0402
        deadline = time.monotonic() + 5
        while client.get_server_time_offset() is None and time.monotonic() < deadline:
            time.sleep(0.05)
        assert client.get_server_time_offset() is not None
        state = TimeSyncEventData.State
        assert server.get_time_sync_status().state == state.SERVER
        status = client.get_time_sync_status()
        assert status.valid
        assert status.state == (state.TRACKING if udp_available else state.COARSE)
        assert status.sample_age >= 0
        assert status.uncertainty >= status.rtt2
        assert abs(status.drift_ppm) <= 200
        publisher = server.get_integer_topic("timestamp-test").publish()
        subscriber = client.get_integer_topic("timestamp-test").subscribe(0)
        publisher.set(7, 123_456_789)
        server.flush()
        deadline = time.monotonic() + 5
        while subscriber.get_atomic().time == 0 and time.monotonic() < deadline:
            time.sleep(0.05)
        value = subscriber.get_atomic()
        assert value.value == 7
        assert value.server_time == 123_456_789
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)
        occupied.close()


def test_explicit_write_after_default_replay(server_options):
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    try:
        server_options.port = 10050
        original = server.get_integer_topic("target").publish()
        target = server.get_integer_topic("target").subscribe(0)
        ready = server.get_integer_topic("ready").subscribe(0)
        original.set(42)
        server.start_server(server_options)

        publisher = client.get_integer_topic("target").publish()
        publisher.set_default(7)
        client.set_server("127.0.0.1", server_options.port)
        client.start_client("default-replay")
        deadline = time.monotonic() + 5
        while client.get_server_time_offset() is None:
            assert time.monotonic() < deadline
            time.sleep(0.01)
        # Wait for the server to process the startup replay.
        marker = client.get_integer_topic("ready").publish()
        marker.set(1)
        client.flush()
        while ready.get() != 1:
            assert time.monotonic() < deadline
            time.sleep(0.01)
        assert target.get() == 42

        publisher.set(7)
        client.flush()
        while target.get() != 7:
            assert time.monotonic() < deadline
            time.sleep(0.01)
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)


@pytest.mark.parametrize("time_sync_only", [False, True])
def test_udp_timeout_keeps_websocket_and_nanosecond_timestamps(
    server_options, time_sync_only
):
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    try:
        server_options.port = 10037
        server.start_server(server_options)
        deadline = time.monotonic() + 10
        while server.get_network_mode() & int(
            NetworkTableInstance.NetworkMode.STARTING
        ):
            assert time.monotonic() < deadline
            time.sleep(0.01)

        # Leave UDP unanswered and forward just one WebSocket connection.
        publisher = server.get_integer_topic("timestamp-test").publish()
        subscriber = client.get_integer_topic("timestamp-test").subscribe(0)
        publisher.set(7, 123_456_789)
        with (
            socket.create_server(("127.0.0.1", 0)) as proxy,
            socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp,
        ):
            proxy.settimeout(6)
            udp.bind(proxy.getsockname())
            client.set_server(*proxy.getsockname())
            options = ClientOptions()
            options.time_sync_only = time_sync_only
            client.start_client("tcp-only", options)
            downstream, _ = proxy.accept()
            with (
                downstream,
                socket.create_connection(("127.0.0.1", 10037)) as upstream,
            ):
                peers = {downstream: upstream, upstream: downstream}
                saw_ping = False
                while client.get_server_time_offset() is None or (
                    not time_sync_only and subscriber.get() != 7
                ):
                    assert time.monotonic() < deadline
                    ready, _, _ = select.select([*peers, udp], [], [], 0.05)
                    for sock in ready:
                        if sock is udp:
                            assert udp.recv(100)[:2] == bytes([2, 1])
                            saw_ping = True
                        else:
                            data = sock.recv(4096)
                            assert data, "unexpected WebSocket reconnect"
                            peers[sock].sendall(data)
                assert saw_ping
                assert client.get_connections()[0].protocol_version == 0x0402
                assert (
                    client.get_time_sync_status().state
                    == TimeSyncEventData.State.COARSE
                )
                if time_sync_only:
                    assert not server.get_connections()
                    assert subscriber.get() == 0
                    # A microsecond RTT timestamp decoded as ns would have a
                    # large offset even on loopback.
                    assert abs(client.get_server_time_offset()) < 1_000_000_000
                else:
                    assert subscriber.get_atomic().server_time == 123_456_789
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)


def _check_cached_time():
    # Freeze the application's value timestamp, including on the server.
    cached = _now()
    _set_now(cached)
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    try:
        server.start_server(
            ServerOptions(persist_filename="", listen_address="127.0.0.1", port=10047)
        )
        client.set_server("127.0.0.1", 10047)
        client.start_client(
            "cached", ClientOptions(time_sync_mode=TimeSyncMode.REQUIRE_UDP)
        )
        deadline = time.monotonic() + 5
        while client.get_server_time_offset() is None:
            assert time.monotonic() < deadline
            time.sleep(0.01)
        assert _now() == cached
        status = client.get_time_sync_status()
        assert status.state == TimeSyncEventData.State.TRACKING
        assert abs(status.server_time_offset) < 10_000_000
        assert status.sample_age > 0
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)


def test_udp_sync_ignores_cached_value_time():
    # SetNow is process-wide and cannot be reset.
    child = multiprocessing.get_context("spawn").Process(target=_check_cached_time)
    child.start()
    child.join(10)
    if child.is_alive():
        child.kill()
        child.join()
    assert child.exitcode == 0


@pytest.mark.parametrize("prefix", ["tsp2", "rtt"])
def test_clock_only_server_times_out_silent_peers(server_options, prefix):
    server = NetworkTableInstance.create()
    try:
        server_options.port = 10048
        server.start_server(server_options)
        deadline = time.monotonic() + 5
        while server.get_network_mode() & int(
            NetworkTableInstance.NetworkMode.STARTING
        ):
            assert time.monotonic() < deadline
            time.sleep(0.01)
        protocol = f"{prefix}.networktables.first.wpi.edu"
        with socket.create_connection(("127.0.0.1", server_options.port), 5) as peer:
            peer.sendall(
                (
                    "GET /nt/silent HTTP/1.1\r\n"
                    "Host: localhost\r\n"
                    "Connection: Upgrade\r\n"
                    "Upgrade: websocket\r\n"
                    "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                    "Sec-WebSocket-Version: 13\r\n"
                    f"Sec-WebSocket-Protocol: {protocol}\r\n\r\n"
                ).encode()
            )
            # Withhold PONGs. A connection with no frames after the upgrade
            # must still time out, even if no NT client was registered.
            data = bytearray()
            while chunk := peer.recv(4096):
                data.extend(chunk)
                assert time.monotonic() < deadline
            headers, frames = data.split(b"\r\n\r\n", 1)
            assert b"101 Switching Protocols" in headers
            assert protocol.encode() in headers
            assert frames[0] == 0x89  # WebSocket PING
            assert b"connection timed out" in frames
            assert not server.get_connections()
    finally:
        NetworkTableInstance.destroy(server)


def test_server_wire_timestamps_nanoseconds(server_options):
    server = NetworkTableInstance.create()
    try:
        server_options.port = 10036
        server.start_server(server_options)
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
            peer.settimeout(2)
            client_time_ns = 123_456_789
            before = _now()
            peer.sendto(struct.pack("<BBQ", 2, 1, client_time_ns), ("127.0.0.1", 10036))
            response = peer.recv(27)
            after = _now()
            version, message_id, echoed_time, received, sent = struct.unpack(
                "<BBQQQ", response
            )
            assert (version, message_id, echoed_time) == (2, 2, client_time_ns)
            assert before <= received <= sent <= after
    finally:
        NetworkTableInstance.destroy(server)


def _pump_until(peers, udp, deadline, done, offset):
    """Forward WebSocket traffic and optionally reply to UDP with a simulated clock."""
    while not done():
        assert time.monotonic() < deadline
        ready, _, _ = select.select([*peers, udp], [], [], 0.01)
        for sock in ready:
            if sock is not udp:
                data = sock.recv(4096)
                assert data, "unexpected WebSocket disconnect"
                peers[sock].sendall(data)
            else:
                ping, addr = udp.recvfrom(100)
                version, kind, sent = struct.unpack("<BBQ", ping)
                assert (version, kind) == (2, 1)
                if offset is not None:
                    now = _now() + offset
                    udp.sendto(
                        struct.pack("<BBQQQ", 2, 2, sent, now, now),
                        addr,
                    )


@pytest.mark.parametrize(
    ("step", "expected", "capture_delay"),
    [
        (30_000_000_000, 51, 0),
        (200_000_000, 50, 0),
        (200_000_000, 51, 0),
        (100_000_000, 51, 150_000_000),
    ],
)
def test_backward_step_uses_server_cache_with_multiple_publishers(
    server_options, step, expected, capture_delay
):
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    other = NetworkTableInstance.create()
    fresh = NetworkTableInstance.create()
    try:
        server_options.port = 10051
        server.start_server(server_options)
        deadline = time.monotonic() + 10
        while server.get_network_mode() & int(
            NetworkTableInstance.NetworkMode.STARTING
        ):
            assert time.monotonic() < deadline
            time.sleep(0.01)
        address = ("127.0.0.1", server_options.port)
        publisher = server.get_integer_topic("target").publish()
        other.set_server(*address)
        other.start_client("other")
        delayed = other.get_integer_topic("target").publish()
        marker = other.get_integer_topic("marker").publish()
        received = client.get_integer_topic("marker").subscribe(0)
        sibling = server.get_integer_topic("target/sibling").publish()
        sibling.set(88)
        # Observe the same prefix without adding a second wire subscription.
        unrelated = client.get_integer_topic("target/sibling").subscribe(
            0, PubSubOptions(keep_duplicates=True, hidden=True)
        )
        observed = client.get_integer_topic("target").subscribe(
            0, PubSubOptions(keep_duplicates=True, poll_storage=10)
        )
        with (
            MultiSubscriber(client, ["tar"], PubSubOptions()),
            socket.create_server(("127.0.0.1", 0)) as proxy,
            socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp,
        ):
            proxy.settimeout(5)
            udp.bind(proxy.getsockname())
            client.set_server(*proxy.getsockname())
            client.start_client(
                "observer", ClientOptions(time_sync_mode=TimeSyncMode.REQUIRE_UDP)
            )
            downstream, _ = proxy.accept()
            with downstream, socket.create_connection(address) as upstream:
                peers = {downstream: upstream, upstream: downstream}
                offset = step

                def pump(done):
                    _pump_until(peers, udp, deadline, done, offset)

                pump(
                    lambda: client.get_time_sync_status().valid
                    and other.get_time_sync_status().valid
                )
                initial = _now() + step
                publisher.set(50, initial)
                server.flush()
                pump(lambda: observed.get() == 50 and unrelated.get() == 88)
                observed.read_queue()
                unrelated.read_queue()

                if expected == 51:
                    # Confirm the original publisher's update in the new epoch
                    # has been forwarded before the delayed packet follows it.
                    barrier = server.get_integer_topic("barrier").publish()
                    forwarded = client.get_integer_topic("barrier").subscribe(0)
                    captured = _now()
                    if capture_delay:
                        # Simulate a vision result published after processing.
                        _pump_until(
                            peers,
                            udp,
                            deadline,
                            lambda: _now() >= captured + capture_delay,
                            None,
                        )
                    publisher.set(51, captured)
                    barrier.set(1)
                    server.flush()
                    _pump_until(
                        peers, udp, deadline, lambda: forwarded.get() == 1, None
                    )

                    if step == 200_000_000:
                        # Let the shorter step elapse between rejections.
                        _pump_until(
                            peers, udp, deadline, lambda: _now() > initial, None
                        )

                # This second publisher's value is forwarded but never retained.
                delayed.set(49, _now() - 1_000_000_000)
                marker.set(1)
                other.flush()
                _pump_until(peers, udp, deadline, lambda: received.get() == 1, None)
                assert observed.get() == 50
                offset = 0
                pump(
                    lambda: client.get_time_sync_status().valid
                    and abs(client.get_time_sync_status().server_time_offset)
                    < 10_000_000
                )
                reference = fresh.get_integer_topic("target").subscribe(0)
                fresh.set_server(*address)
                fresh.start_client("fresh")
                pump(lambda: reference.get() != 0)
                assert reference.get() == expected
                pump(
                    lambda: observed.get() == reference.get()
                    and observed.get_atomic().time != 0
                )
                assert (
                    observed.get_atomic().server_time
                    == reference.get_atomic().server_time
                )
                assert [item.value for item in observed.read_queue()] == (
                    [51] if expected == 51 else []
                )
                publisher.set(52, _now())
                server.flush()
                pump(lambda: observed.get() == 52)
                assert unrelated.read_queue() == []
    finally:
        NetworkTableInstance.destroy(fresh)
        NetworkTableInstance.destroy(other)
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)


@pytest.mark.parametrize("mode", [TimeSyncMode.AUTO, TimeSyncMode.REQUIRE_UDP])
def test_capture_time_survives_acquisition_and_udp_outage(server_options, mode):
    """Forward the WebSocket throughout, but control each UDP reply."""
    state = TimeSyncEventData.State
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    try:
        server_options.port = 10039
        server.start_server(server_options)
        deadline = time.monotonic() + 15
        while server.get_network_mode() & int(
            NetworkTableInstance.NetworkMode.STARTING
        ):
            assert time.monotonic() < deadline
            time.sleep(0.01)
        subscriber = server.get_integer_topic("capture").subscribe(0)
        publisher = client.get_integer_topic("capture").publish()
        remote = server.get_integer_topic("remote").publish()
        local = client.get_integer_topic("remote").subscribe(0)
        once = server.get_integer_topic("once").publish()
        watched = client.get_integer_topic("once").subscribe(0)
        marker = server.get_integer_topic("marker").publish()
        received_marker = client.get_integer_topic("marker").subscribe(0)
        offset = 1_000_000_000
        images = client.get_raw_topic("images").publish("raw")
        received = server.get_raw_topic("images").subscribe("raw", b"")
        with (
            NetworkTableListenerPoller(client) as poller,
            socket.create_server(("127.0.0.1", 0)) as proxy,
            socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as udp,
        ):
            poller.add_time_sync_listener(False)
            proxy.settimeout(5)
            udp.bind(proxy.getsockname())
            client.set_server(*proxy.getsockname())
            client.start_client("vision", ClientOptions(time_sync_mode=mode))
            downstream, _ = proxy.accept()
            with (
                downstream,
                socket.create_connection(("127.0.0.1", 10039)) as upstream,
            ):
                peers = {downstream: upstream, upstream: downstream}

                def pump_until(done, *, reply):
                    _pump_until(peers, udp, deadline, done, offset if reply else None)

                pump_until(client.is_connected, reply=False)
                assert client.get_time_sync_status().state == state.UNSYNCHRONIZED
                for frame in (1, 2):
                    captured = _now() - 100_000_000
                    # Exceed the local queue's 2 MiB budget in one burst.
                    for image in range(20 * (frame - 1) + 1, 20 * frame + 1):
                        images.set(bytes([image]) * (128 * 1024), captured)
                    publisher.set(frame, captured)
                    client.flush()
                    # Exercise the loopback immediate-send path before lock.
                    # A strict client must wait beyond the normal fallback
                    # deadline without reconnecting or using WebSocket time.
                    until = time.monotonic() + (
                        3.3 if mode == TimeSyncMode.REQUIRE_UDP and frame == 1 else 0.15
                    )
                    pump_until(lambda: time.monotonic() >= until, reply=False)
                    assert subscriber.get() == frame - 1
                    assert client.get_server_time_offset() is None
                    assert received.get()[:1] == (b"" if frame == 1 else bytes([20]))
                    pump_until(lambda: subscriber.get() == frame, reply=True)
                    status = client.get_time_sync_status()
                    assert status.state == state.TRACKING
                    assert abs(status.server_time_offset - offset) < 10_000_000
                    # First sample is translated at capture, not at release.
                    assert (
                        subscriber.get_atomic().time
                        == captured + status.server_time_offset
                    )
                    pump_until(
                        lambda: received.get()[:1] == bytes([20 * frame]), reply=True
                    )
                    if frame == 1:
                        pump_until(
                            lambda: client.get_time_sync_status().state
                            == state.HOLDOVER,
                            reply=False,
                        )
                        held = client.get_time_sync_status()
                        assert held.valid
                        assert held.sample_age >= 1_000_000_000
                        assert held.uncertainty > status.uncertainty
                        pump_until(
                            lambda: client.get_time_sync_status().state == state.STALE,
                            reply=False,
                        )
                        assert not client.get_time_sync_status().valid
                        assert client.is_connected()

                        # A server clock step can put a cached value in the
                        # future until the new UDP estimate is installed.
                        offset += 30_000_000_000
                        sent = _now() + offset
                        remote.set(82, sent)
                        server.flush()
                        pump_until(lambda: local.get() == 82, reply=False)
                        assert local.get_atomic().time > _now() + 20_000_000_000

                cached = local.get_atomic()
                assert cached.server_time == sent
                assert abs(cached.time - (sent - offset)) < 10_000_000
                remote.set(83, sent + 1_000_000)
                once.set(50, sent + 1_000_000)
                server.flush()
                pump_until(
                    lambda: local.get() == 83 and watched.get() == 50, reply=True
                )

                # Step back to the original epoch. The old cached server
                # timestamp now maps 30 seconds into the client's future.
                offset -= 30_000_000_000
                # Deliver a one-time update before any UDP probe can detect
                # the step. A fresh topic confirms WebSocket delivery.
                changed = _now() + offset
                once.set(51, changed)
                marker.set(1, changed)
                server.flush()
                pump_until(lambda: received_marker.get() == 1, reply=False)
                assert watched.get() == 50

                def reacquired():
                    current = client.get_time_sync_status()
                    return (
                        current.state == state.TRACKING
                        and abs(current.server_time_offset - offset) < 10_000_000
                    )

                pump_until(reacquired, reply=True)
                # The server's retained value arrives over the WebSocket.
                pump_until(lambda: watched.get() == 51, reply=True)
                recovered = watched.get_atomic()
                assert recovered.value == 51
                assert recovered.server_time == changed
                assert abs(recovered.time - (changed - offset)) < 10_000_000
                cached = local.get_atomic()
                assert cached.value == 83
                assert cached.server_time == sent + 1_000_000
                assert cached.time == 0
                remote.set(84, _now() + offset)
                server.flush()
                pump_until(lambda: local.get() == 84, reply=True)

                client.stop_client()
                events = poller.read_queue()
                assert all(event.is_(EventFlags.TIME_SYNC) for event in events)
                # Updates can repeat a state. Check the transitions in order,
                # including holdover while the estimate is still usable.
                updates = ((event.data.state, event.data.valid) for event in events)
                transitions = [change for change, _ in groupby(updates)]
                assert transitions[:4] == [
                    (state.TRACKING, True),
                    (state.HOLDOVER, True),
                    (state.STALE, False),
                    (state.TRACKING, True),
                ]
                # The three disagreeing probes can straddle the holdover
                # deadline if one or more replies are delayed or rejected.
                recovery = [
                    (state.STALE, False),
                    (state.TRACKING, True),
                    (state.UNSYNCHRONIZED, False),
                ]
                assert transitions[4:] in (
                    recovery,
                    [(state.HOLDOVER, True), *recovery],
                )
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)


@pytest.mark.parametrize(
    "mode", [TimeSyncMode.AUTO, TimeSyncMode.REQUIRE_UDP, TimeSyncMode.WEBSOCKET]
)
@pytest.mark.parametrize("time_sync_only", [False, True])
def test_client_time_sync_subprotocols(mode, time_sync_only):
    client = NetworkTableInstance.create()
    try:
        with socket.create_server(("127.0.0.1", 0)) as server:
            server.settimeout(5)
            client.set_server(*server.getsockname())
            client.start_client(
                "vision",
                ClientOptions(time_sync_mode=mode, time_sync_only=time_sync_only),
            )
            peer, _ = server.accept()
            with peer:
                peer.settimeout(2)
                request = b""
                while b"\r\n\r\n" not in request:
                    data = peer.recv(4096)
                    assert data
                    request += data
                protocols = [
                    protocol.strip()
                    for line in request.splitlines()
                    if line.lower().startswith(b"sec-websocket-protocol:")
                    for protocol in line.split(b":", 1)[1].split(b",")
                ]
                expected = []
                if mode != TimeSyncMode.WEBSOCKET:
                    expected.append(
                        b"tsp2.networktables.first.wpi.edu"
                        if time_sync_only
                        else b"v4.2.tsp2.networktables.first.wpi.edu"
                    )
                if mode != TimeSyncMode.REQUIRE_UDP:
                    if time_sync_only:
                        expected.append(b"rtt.networktables.first.wpi.edu")
                    else:
                        expected.extend(
                            [
                                b"v4.2.networktables.first.wpi.edu",
                                b"v4.1.networktables.first.wpi.edu",
                                b"networktables.first.wpi.edu",
                            ]
                        )
                assert protocols == expected
    finally:
        NetworkTableInstance.destroy(client)
