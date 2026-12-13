import typing as T

import pytest

from wpiutil import Alert
from wpilib.simulation import AlertSim

Level = Alert.Level


@pytest.fixture(scope="function")
def group_name(request):
    AlertSim.reset_data()
    group_name = f"AlertTest_{request.node.name}"
    yield group_name
    AlertSim.reset_data()


def get_active_alerts(level: Alert.Level) -> list[str]:
    return [a.text for a in AlertSim.get_all() if a.level == level and a.is_active()]


def is_alert_active(text: str, level: Alert.Level):
    matches = [
        a
        for a in AlertSim.get_all()
        if a.level == level and a.text == text and a.is_active()
    ]
    return len(matches) > 0


def assert_state(
    level: Alert.Level,
    expected_state: list[str],
):
    assert expected_state == get_active_alerts(level)


def test_no_alerts_initially(group_name):
    assert AlertSim.get_count() == 0
    assert not AlertSim.get_all()


def test_unknown_producer_level_uses_low_priority(group_name):
    with Alert(group_name, "vendor", "message", Level(255)) as alert:
        alert.set(True)
        (active,) = AlertSim.get_active()
        assert active.level == Level.LOW


def test_no_alerts_after_reset(group_name):
    with Alert(group_name, "alert", "alert", Alert.Level.HIGH) as alert:

        alert.set(True)
        assert is_alert_active("alert", Alert.Level.HIGH)

        AlertSim.reset_data()
        assert AlertSim.get_count() == 0
        assert not AlertSim.get_all()


def test_set_unset_single(group_name):
    with Alert(group_name, "one", "one", Alert.Level.HIGH) as one:

        assert not is_alert_active("one", Alert.Level.HIGH)

        one.set(True)
        assert is_alert_active("one", Alert.Level.HIGH)

        one.set(False)
        assert not is_alert_active("one", Alert.Level.HIGH)


def test_set_unset_multiple(group_name):
    with (
        Alert(group_name, "one", "one", Alert.Level.HIGH) as one,
        Alert(group_name, "two", "two", Alert.Level.LOW) as two,
    ):

        assert not is_alert_active("one", Alert.Level.HIGH)
        assert not is_alert_active("two", Alert.Level.LOW)

        one.set(True)
        assert is_alert_active("one", Alert.Level.HIGH)
        assert not is_alert_active("two", Alert.Level.LOW)

        one.set(True)
        two.set(True)
        assert is_alert_active("one", Alert.Level.HIGH)
        assert is_alert_active("two", Alert.Level.LOW)

        one.set(False)
        assert not is_alert_active("one", Alert.Level.HIGH)
        assert is_alert_active("two", Alert.Level.LOW)


def test_set_is_idempotent(group_name):
    with (
        Alert(group_name, "A", "A", Alert.Level.LOW) as a,
        Alert(group_name, "B", "B", Alert.Level.LOW) as b,
        Alert(group_name, "C", "C", Alert.Level.LOW) as c,
    ):

        a.set(True)
        b.set(True)
        c.set(True)

        start_state = get_active_alerts(Alert.Level.LOW)
        assert set(start_state) == {"A", "B", "C"}

        b.set(True)
        assert_state(Alert.Level.LOW, start_state)

        a.set(True)
        assert_state(Alert.Level.LOW, start_state)


def test_close_unsets_alert(group_name):
    with Alert(group_name, "alert", "alert", Alert.Level.MEDIUM) as alert:
        alert.set(True)
        assert is_alert_active("alert", Alert.Level.MEDIUM)
    assert not is_alert_active("alert", Alert.Level.MEDIUM)
    assert AlertSim.get_count() == 0


def test_close_releases_duplicate_id(group_name):
    with Alert(group_name, "alert", "first", Alert.Level.HIGH) as first:
        first.set(True)

    assert AlertSim.get_count() == 0

    with Alert(group_name, "alert", "second", Alert.Level.HIGH) as second:
        second.set(True)
        assert is_alert_active("second", Alert.Level.HIGH)


def test_auto_generated_ids(group_name):
    with (
        Alert("text", Alert.Level.LOW) as first,
        Alert("text", Alert.Level.LOW) as second,
    ):
        infos = AlertSim.get_all()
        assert len(infos) == 2
        for info in infos:
            assert info.group == "Alerts"
            assert info.id.startswith("auto-")
            assert info.text == "text"
            assert info.level == Alert.Level.LOW
        first_id = int(infos[0].id.removeprefix("auto-"))
        assert infos[1].id == f"auto-{first_id + 1}"

        first.set(True)
        assert first.get()
        assert not second.get()

    assert AlertSim.get_count() == 0
    AlertSim.reset_data()

    with Alert("text", Alert.Level.LOW) as third:
        assert third
        infos = AlertSim.get_all()
        assert len(infos) == 1
        assert infos[0].id == f"auto-{first_id + 2}"


def test_duplicate_text_warns(group_name, capfd):
    with Alert(group_name, "id", "initial", Alert.Level.HIGH) as first:
        first.set_text("duplicate text")
        assert capfd.readouterr().err == ""
        with Alert("duplicate text", Alert.Level.LOW) as second:
            second.set(True)
            assert second.get()
            assert not first.get()
            assert AlertSim.get_count() == 2
        assert (
            'Warning: An alert with text "duplicate text" already exists.'
            in capfd.readouterr().err
        )


def test_distinct_and_reused_text_do_not_warn(group_name, capfd):
    with (
        Alert("text", Alert.Level.LOW) as first,
        Alert("other text", Alert.Level.LOW),
        Alert("id", "text", Alert.Level.LOW),
    ):
        first.set_text("updated")
    with Alert("text", Alert.Level.LOW):
        AlertSim.reset_data()
        with Alert("text", Alert.Level.LOW):
            assert AlertSim.get_count() == 1
    assert capfd.readouterr().err == ""


def test_auto_id_collision_raises_without_warning(group_name, capfd):
    with Alert("text", Alert.Level.LOW):
        first_id = int(AlertSim.get_all()[0].id.removeprefix("auto-"))
        with Alert(f"auto-{first_id + 1}", "text", Alert.Level.LOW):
            with pytest.raises(RuntimeError, match="Alert already allocated"):
                Alert("text", Alert.Level.LOW)
            assert AlertSim.get_count() == 2
    assert capfd.readouterr().err == ""


@pytest.mark.parametrize("group", [None, "Alerts", "custom"])
def test_duplicate_id_raises(group_name, capfd, group):
    args = ("alert", "first", Alert.Level.HIGH)
    if group is not None:
        args = (group, *args)
    with Alert(*args) as first:
        first.set(True)

        with pytest.raises(RuntimeError, match="Alert already allocated"):
            Alert(*args)

        assert AlertSim.get_count() == 1
        assert is_alert_active("first", Alert.Level.HIGH)
        assert capfd.readouterr().err == ""


def test_set_text_while_unset(group_name):
    with Alert(group_name, "BEFORE", "BEFORE", Alert.Level.LOW) as alert:
        assert alert.get_text() == "BEFORE"
        alert.set(True)
        assert is_alert_active("BEFORE", Alert.Level.LOW)
        alert.set(False)
        assert not is_alert_active("BEFORE", Alert.Level.LOW)
        alert.set_text("AFTER")
        assert alert.get_text() == "AFTER"
        alert.set(True)
        assert not is_alert_active("BEFORE", Alert.Level.LOW)
        assert is_alert_active("AFTER", Alert.Level.LOW)


def test_set_text_while_set(group_name):
    with Alert(group_name, "BEFORE", "BEFORE", Alert.Level.LOW) as alert:
        assert alert.get_text() == "BEFORE"
        alert.set(True)
        assert is_alert_active("BEFORE", Alert.Level.LOW)
        alert.set_text("AFTER")
        assert alert.get_text() == "AFTER"
        assert not is_alert_active("BEFORE", Alert.Level.LOW)
        assert is_alert_active("AFTER", Alert.Level.LOW)


def test_get_active(group_name):
    with (
        Alert(group_name, "A", "A", Alert.Level.HIGH) as a,
        Alert(group_name, "B", "B", Alert.Level.HIGH) as b,
        Alert(group_name, "C", "C", Alert.Level.HIGH) as c,
    ):

        a.set(True)
        b.set(True)
        c.set(False)

        active = AlertSim.get_active()
        all_alerts = AlertSim.get_all()

        assert len(active) == 2
        assert len(all_alerts) == 3
        assert {a.id for a in all_alerts} == {"A", "B", "C"}

        active_texts = [a.text for a in active]
        assert set(active_texts) == {"A", "B"}

        a.set(False)
        active = AlertSim.get_active()
        all_alerts = AlertSim.get_all()
        assert len(active) == 1
        assert len(all_alerts) == 3
        assert active[0].text == "B"
