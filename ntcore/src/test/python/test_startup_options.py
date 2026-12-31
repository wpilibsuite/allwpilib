from ntcore import ClientOptions, NetworkTableInstance, ServerOptions


def test_startup_options_defaults():
    client = ClientOptions()
    server = ServerOptions()
    assert type(client).__name__ == "ClientOptions"
    assert type(server).__name__ == "ServerOptions"
    for options in (client, server):
        assert not hasattr(options, "struct_size")
        assert not hasattr(options, "struct_version")
    assert server.persist_filename == "networktables.json"
    assert server.listen_address == ""
    assert server.mdns_service == ""
    assert server.port == NetworkTableInstance.DEFAULT_PORT
    assert ServerOptions(mdns_service="robot").mdns_service == "robot"


def test_start_client_options():
    inst = NetworkTableInstance.create()
    try:
        inst.start_client("test", ClientOptions())
        inst.stop_client()
    finally:
        NetworkTableInstance.destroy(inst)
