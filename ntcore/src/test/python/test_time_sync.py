import select
import socket
import struct
import time

import pytest

from ntcore import NetworkTableInstance, ServerOptions, _now


@pytest.mark.parametrize("udp_available", [True, False])
def test_server_client_protocol_version_and_value_timestamps(tmp_path, udp_available):
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    occupied = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        port = 10033
        if not udp_available:
            occupied.bind(("127.0.0.1", 0))
            port = occupied.getsockname()[1]
        server.start_server(
            ServerOptions(
                persist_filename=str(tmp_path / "nt.json"),
                listen_address=" 127.0.0.1 ",
                port=port,
            )
        )
        client.set_server("127.0.0.1", port)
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
        expected_version = 0x0402 if udp_available else 0x0401
        assert server_connections[0].protocol_version == expected_version
        assert client_connections[0].protocol_version == expected_version
        deadline = time.monotonic() + 5
        while client.get_server_time_offset() is None and time.monotonic() < deadline:
            time.sleep(0.05)
        assert client.get_server_time_offset() is not None
        publisher = server.get_integer_topic("timestamp-test").publish()
        subscriber = client.get_integer_topic("timestamp-test").subscribe(0)
        publisher.set(7, 123_456_789)
        server.flush()
        deadline = time.monotonic() + 5
        while subscriber.get_atomic().time == 0 and time.monotonic() < deadline:
            time.sleep(0.05)
        value = subscriber.get_atomic()
        assert value.value == 7
        assert value.server_time == (123_456_789 if udp_available else 123_456_000)
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)
        occupied.close()


def test_retry_without_udp_when_pings_go_unanswered(tmp_path):
    server = NetworkTableInstance.create()
    client = NetworkTableInstance.create()
    try:
        server.start_server(
            ServerOptions(
                persist_filename=str(tmp_path / "nt.json"),
                listen_address="127.0.0.1",
                port=10037,
            )
        )
        deadline = time.monotonic() + 10
        while server.get_network_mode() & int(
            NetworkTableInstance.NetworkMode.STARTING
        ):
            assert time.monotonic() < deadline
            time.sleep(0.01)

        # Forward only the WebSocket stream. Both ends support NT 4.2, but
        # the first connection cannot get a UDP time-sync reply.
        with socket.create_server(("127.0.0.1", 0)) as proxy:
            proxy.settimeout(6)
            client.set_server(*proxy.getsockname())
            client.start_client("tcp-only")
            for version in (0x0402, 0x0401):
                downstream, _ = proxy.accept()
                with (
                    downstream,
                    socket.create_connection(("127.0.0.1", 10037)) as upstream,
                ):
                    peers = {downstream: upstream, upstream: downstream}
                    connected = False
                    while time.monotonic() < deadline:
                        connections = client.get_connections()
                        if connections:
                            connected = True
                            assert connections[0].protocol_version == version
                            if client.get_server_time_offset() is not None:
                                assert version == 0x0401
                                return
                        ready, _, _ = select.select(list(peers), [], [], 0.05)
                        if ready:
                            data = ready[0].recv(4096)
                            if not data:
                                break
                            peers[ready[0]].sendall(data)
                    assert connected
            pytest.fail("client failed to synchronize using NT 4.1")
    finally:
        NetworkTableInstance.destroy(client)
        NetworkTableInstance.destroy(server)


def test_server_wire_timestamps_nanoseconds(tmp_path):
    server = NetworkTableInstance.create()
    try:
        server.start_server(
            ServerOptions(
                persist_filename=str(tmp_path / "nt.json"),
                listen_address="127.0.0.1",
                port=10036,
            )
        )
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
