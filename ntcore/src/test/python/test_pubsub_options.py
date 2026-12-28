import ntcore


def test_pubsub_options(nt: ntcore.NetworkTableInstance):
    options = ntcore.PubSubOptions(poll_storage=2, keep_duplicates=True)
    assert type(options).__name__ == "PubSubOptions"
    assert not hasattr(options, "struct_size")
    assert not hasattr(options, "struct_version")
    assert options.periodic == ntcore.PubSubOptions.DEFAULT_PERIODIC

    topic = nt.get_double_topic("options")
    pub = topic.publish(options)
    sub = topic.subscribe(0.0, options)
    pub.set(1.0)
    pub.set(2.0)
    pub.set(2.0)
    assert [sample.value for sample in sub.read_queue()] == [2.0, 2.0]
