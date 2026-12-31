from ntcore import meta


def test_unknown_metadata_fields():
    data = b"\x91\x82\xa1x" + b"\x91" * 32 + b"\xc0\xa3uid\x07"
    assert meta.decode_client_publishers(data)[0].uid == 7
    assert meta.decode_client_publishers(data[:4] + b"\x91" + data[4:]) is None


def test_invalid_metadata_containers():
    for decode in (
        meta.decode_client_publishers,
        meta.decode_client_subscribers,
        meta.decode_topic_publishers,
        meta.decode_topic_subscribers,
        meta.decode_clients,
    ):
        assert decode(b"\x91\x81") is None
        assert decode(b"\x91\xdf\xff\xff\xff\xff") is None

    assert meta.decode_client_subscribers(b"\x91\x81\xa7options\x81\xa3all") is None
