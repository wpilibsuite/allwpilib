from ntcore import meta


def test_unknown_metadata_fields():
    data = b"\x91\x82\xa1x" + b"\x91" * 32 + b"\xc0\xa3uid\x07"
    assert meta.decode_client_publishers(data)[0].uid == 7
    assert meta.decode_client_publishers(data[:4] + b"\x91" + data[4:]) is None
