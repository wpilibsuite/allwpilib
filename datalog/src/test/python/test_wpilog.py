import dataclasses
from collections.abc import Iterator
from contextlib import contextmanager
from pathlib import Path
from time import monotonic, sleep

import pytest
import wpilog
from wpiutil import wpistruct


@wpistruct.make_wpistruct(name="ThingA")
@dataclasses.dataclass
class ThingA:
    value: wpistruct.uint8 = 0


@wpistruct.make_wpistruct(name="ThingArray2")
@dataclasses.dataclass
class ThingArray2:
    data: tuple[ThingA, ThingA]


@contextmanager
def _log(
    tmp_path: Path,
    filename: str,
    expected_size: int,
) -> Iterator[wpilog.DataLogWriter]:
    path = tmp_path / filename
    with wpilog.DataLogWriter(str(path)) as log:
        yield log
    assert path.stat().st_size == expected_size


def test_datalog_writer_context_manager_stops_writer(tmp_path: Path):
    path = tmp_path / "context-manager.wpilog"
    with wpilog.DataLogWriter(str(path)) as log:
        entry = log.start("test", "int64", "", 1)
        log.append_integer(entry, 1, 2)
        assert path.stat().st_size == 0

    assert path.stat().st_size == 54


def test_background_overflow_reported_once_until_drain(tmp_path: Path, capfd):
    path = tmp_path / "overflow.wpilog"
    payload = b"\x5a" * (2 * 1024 * 1024 - 1) + b"\xa5"
    log = wpilog.DataLogBackgroundWriter(str(tmp_path), path.name, 30.0)
    try:
        entry = log.start("raw", "raw", "", 1000)
        for i in range(1, 3):
            log.append_raw(entry, payload, i * 1000)
            log.flush()

            # Wait for output so the next append starts a new overflow episode.
            deadline = monotonic() + 2.0
            while not path.exists() or path.stat().st_size < i * len(payload):
                assert monotonic() < deadline, "background writer did not drain"
                sleep(0.01)
            assert (
                capfd.readouterr().err.count("outgoing buffers exceeded threshold") == 1
            )
    finally:
        del log

    reader = wpilog.DataLogReader(str(path))
    assert reader.is_valid()
    records = [
        (record.get_timestamp(), record.get_raw())
        for record in reader
        if record.get_entry() == entry
    ]
    assert records == [(1000, payload), (2000, payload)]


def test_background_queued_restarts_preserve_records(tmp_path: Path):
    log = wpilog.DataLogBackgroundWriter(str(tmp_path), "0.wpilog", 30.0)
    try:
        finished = log.start("finished", "boolean")
        log.finish(finished)
        entry = log.start("value", "int64")
        for i in range(3):
            if i:
                log.set_filename(f"{i}.wpilog")
                log.resume()
            log.append_integer(entry, i, 1000)
            log.stop()
            log.append_integer(entry, -1, 2000)
    finally:
        del log

    values = []
    for i in range(3):
        reader = wpilog.DataLogReader(str(tmp_path / f"{i}.wpilog"))
        assert reader.is_valid()
        starts = []
        for record in reader:
            if record.is_start():
                starts.append(record.get_start_data().entry)
            elif record.get_entry() == entry:
                values.append(record.get_integer())
        assert starts == ([finished, entry] if i == 0 else [entry])
    assert values == [0, 1, 2]


def test_background_retry_uses_latest_metadata_after_failed_open(tmp_path: Path):
    directory = tmp_path / "missing"
    log = wpilog.DataLogBackgroundWriter(str(directory), "first.wpilog", 30.0)
    try:
        deadline = monotonic() + 2
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "background open did not fail"
            sleep(0.01)
        entry = log.start("value", "int64")
        for _ in range(512):
            log.set_metadata(entry, "x" * 4096)
        log.resume()
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "background retry did not fail"
            sleep(0.01)
        log.set_metadata(entry, "latest")
        log.append_integer(entry, -1, 1000)
        directory.mkdir()
        log.set_filename("retry.wpilog")
        log.resume()
        log.set_metadata(entry, "live", 1000)
        log.append_integer(entry, 42, 2000)
    finally:
        del log

    reader = wpilog.DataLogReader(str(directory / "retry.wpilog"))
    assert reader.is_valid()
    records = iter(reader)
    assert next(records).get_start_data().metadata == "latest"
    change = next(records)
    assert change.get_set_metadata_data().metadata == "live"
    assert change.get_timestamp() == 1000
    assert next(records).get_integer() == 42
    assert next(records, None) is None


def test_background_resume_drains_retained_header(tmp_path: Path):
    directory = tmp_path / "missing"
    path = directory / "retry.wpilog"
    # Trigger an automatic flush without filling the entire buffer.
    header = "h" * (600 * 1024)
    log = wpilog.DataLogBackgroundWriter(str(directory), "first.wpilog", 30.0, header)
    try:
        log.stop()
        log.resume()
        deadline = monotonic() + 2
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "background open did not fail"
            sleep(0.01)
        directory.mkdir()
        log.set_filename(path.name)
        log.resume()
        while not path.exists() or path.stat().st_size < len(header):
            assert monotonic() < deadline, "resume did not drain the header"
            sleep(0.01)
    finally:
        del log

    reader = wpilog.DataLogReader(str(path))
    assert reader.is_valid()
    assert reader.get_extra_header() == header


@pytest.mark.parametrize("flush", [True, False])
def test_background_flush_or_close_retries_failed_open(tmp_path: Path, flush: bool):
    directory = tmp_path / "missing"
    path = directory / "first.wpilog"
    log = wpilog.DataLogBackgroundWriter(str(directory), path.name, 30.0)
    try:
        deadline = monotonic() + 2
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "background open did not fail"
            sleep(0.01)
        log.add_schema("struct:Test", "structschema", "int32 x")
        directory.mkdir()
        if flush:
            log.flush()
            while not path.exists() or path.stat().st_size <= 12:
                assert monotonic() < deadline, "flush did not retry the open"
                sleep(0.01)
    finally:
        del log

    reader = wpilog.DataLogReader(str(path))
    assert reader.is_valid()
    records = iter(reader)
    assert next(records).get_start_data().name == "/.schema/struct:Test"
    assert next(records).get_raw() == b"int32 x"
    assert next(records, None) is None


@pytest.mark.parametrize("overlong", [False, True])
def test_background_retries_automatically_when_directory_appears(
    tmp_path: Path, overlong: bool
):
    directory = tmp_path / "missing"
    filename = "x" * 300 if overlong else "first.wpilog"
    log = wpilog.DataLogBackgroundWriter(str(directory), filename, 0.01)
    try:
        deadline = monotonic() + 2
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "background open did not fail"
            sleep(0.01)
        entry = log.start("value", "int64")
        directory.mkdir()
        while log.get_buffer_free_space() == 0:
            assert monotonic() < deadline, "background open did not recover"
            sleep(0.01)
        log.append_integer(entry, 42, 2000)
    finally:
        del log

    (path,) = directory.iterdir()
    if overlong:
        assert path.name.startswith("wpilog_")
    else:
        assert path.name == filename
    reader = wpilog.DataLogReader(str(path))
    assert reader.is_valid()
    records = iter(reader)
    assert next(records).get_start_data().name == "value"
    assert next(records).get_integer() == 42


def test_background_transfer_after_failed_retry_includes_buffered_header(
    tmp_path: Path,
):
    source = tmp_path / "missing"
    dest = tmp_path / "dest"
    dest.mkdir()
    renamed = source / "renamed.wpilog"
    log = wpilog.DataLogBackgroundWriter(str(source), "first.wpilog", 30.0, "extra")
    try:
        deadline = monotonic() + 2
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "background open did not fail"
            sleep(0.01)
        # Let the transfer's retry fail before resuming with a writable directory.
        log.set_dir(str(dest), 12)
        sleep(0.1)
        source.mkdir()
        log.resume()
        while not (source / "first.wpilog").exists():
            assert monotonic() < deadline, "resume did not reopen the file"
            sleep(0.01)
        log.set_filename(renamed.name)
        while not renamed.exists() and not (dest / renamed.name).exists():
            assert monotonic() < deadline, "rename did not complete"
            sleep(0.01)
    finally:
        del log
    assert not (dest / renamed.name).exists()
    reader = wpilog.DataLogReader(str(renamed))
    assert reader.is_valid()
    assert reader.get_extra_header() == "extra"


def test_background_rotation_number_after_retry(tmp_path: Path):
    directory = tmp_path / "logs"
    directory.mkdir()
    first = directory / "Event_Q123.wpilog"
    second = directory / "Event_Q123.2.wpilog"
    third = directory / "Event_Q123.3.wpilog"
    log = wpilog.DataLogBackgroundWriter(str(directory), first.name, 30.0)
    try:
        deadline = monotonic() + 2
        while not first.exists():
            assert monotonic() < deadline, "initial open did not complete"
            sleep(0.01)
        first.rename(tmp_path / "first.wpilog")
        directory.rename(tmp_path / "away")
        # Trigger the periodic deletion check while the directory is unavailable.
        while log.get_buffer_free_space() != 0:
            assert monotonic() < deadline, "rotation did not fail"
            log.flush()
            sleep(0.01)
        directory.mkdir()
        log.resume()
        while not second.exists():
            assert monotonic() < deadline, "resume did not open the second segment"
            sleep(0.01)
        second.rename(tmp_path / "second.wpilog")
        while not third.exists():
            assert monotonic() < deadline, "rotation did not open the third segment"
            log.flush()
            sleep(0.01)
    finally:
        del log
    assert not (directory / "Event_Q123.2.2.wpilog").exists()
    assert wpilog.DataLogReader(str(third)).is_valid()


def test_background_transfer_preserves_records(tmp_path: Path):
    source = tmp_path / "source"
    dest = tmp_path / "dest"
    source.mkdir()
    dest.mkdir()
    log = wpilog.DataLogBackgroundWriter(str(source), "test.wpilog", 30.0, "extra")
    try:
        entry = log.start("integer", "int64", "metadata", 1)
        log.append_integer(entry, 42, 2000)
        log.set_dir(str(dest), 100000)
        deadline = monotonic() + 2
        while log.get_dir() != str(dest):
            assert monotonic() < deadline, "background transfer did not complete"
            sleep(0.01)
        assert not (source / "test.wpilog").exists()
        log.append_integer(entry, 43, 3000)
        log.set_filename("renamed.wpilog")
    finally:
        del log
    reader = wpilog.DataLogReader(str(dest / "renamed.wpilog"))
    assert reader.is_valid()
    assert reader.get_extra_header() == "extra"
    assert [
        (record.get_timestamp(), record.get_integer())
        for record in reader
        if record.get_entry() == entry
    ] == [(2000, 42), (3000, 43)]


@pytest.mark.parametrize("failure", ["size", "missing", "collision"])
def test_background_transfer_failure(tmp_path: Path, failure: str):
    dest = tmp_path / "dest"
    if failure != "missing":
        dest.mkdir()
    if failure == "collision":
        (dest / "test.wpilog").write_bytes(b"preserve me")
    log = wpilog.DataLogBackgroundWriter(str(tmp_path), "test.wpilog", 30.0)
    try:
        entry = log.start("integer", "int64", "", 1)
        log.append_integer(entry, 42, 2)
        log.set_dir(str(dest), 12 if failure == "size" else 100000)
        log.append_integer(entry, 43, 3)
    finally:
        del log
    reader = wpilog.DataLogReader(str(tmp_path / "test.wpilog"))
    assert reader.is_valid()
    assert [
        record.get_integer() for record in reader if record.get_entry() == entry
    ] == [42, 43]
    if failure == "collision":
        assert (dest / "test.wpilog").read_bytes() == b"preserve me"
    else:
        assert not (dest / "test.wpilog").exists()


def test_simple_int(tmp_path: Path):
    with _log(tmp_path, "simple-int.wpilog", 54) as log:
        entry = log.start("test", "int64", "", 1)
        log.append_integer(entry, 1, 2)


@pytest.mark.parametrize(
    ("entry_cls", "value", "expected_size"),
    [
        (wpilog.BooleanLogEntry, False, 46),
        (wpilog.IntegerLogEntry, 5, 51),
        (wpilog.FloatLogEntry, 5.0, 47),
        (wpilog.DoubleLogEntry, 5.0, 52),
        (wpilog.StringLogEntry, "x", 45),
    ],
)
def test_primitive_append(tmp_path: Path, entry_cls, value, expected_size: int):
    with _log(tmp_path, f"{entry_cls.__name__}-append.wpilog", expected_size) as log:
        entry = entry_cls(log, "a", 5)
        entry.append(value, 7)


def test_boolean_update(tmp_path: Path):
    with _log(tmp_path, "boolean-first.wpilog", 46) as log:
        entry = wpilog.BooleanLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(False, 7)
        assert entry.has_last_value()
        assert entry.get_last_value() is False

    with _log(tmp_path, "boolean-duplicate.wpilog", 46) as log:
        entry = wpilog.BooleanLogEntry(log, "a", 5)
        entry.update(False, 7)
        entry.update(False, 8)
        assert entry.has_last_value()
        assert entry.get_last_value() is False

    with _log(tmp_path, "boolean-changed.wpilog", 51) as log:
        entry = wpilog.BooleanLogEntry(log, "a", 5)
        entry.update(False, 7)
        entry.update(False, 8)
        entry.update(True, 9)
        assert entry.has_last_value()
        assert entry.get_last_value() is True


def test_integer_update(tmp_path: Path):
    with _log(tmp_path, "integer-first.wpilog", 51) as log:
        entry = wpilog.IntegerLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(0, 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == 0

    with _log(tmp_path, "integer-duplicate.wpilog", 51) as log:
        entry = wpilog.IntegerLogEntry(log, "a", 5)
        entry.update(0, 7)
        entry.update(0, 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == 0

    with _log(tmp_path, "integer-changed.wpilog", 63) as log:
        entry = wpilog.IntegerLogEntry(log, "a", 5)
        entry.update(0, 7)
        entry.update(0, 8)
        entry.update(2, 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == 2


def test_float_update(tmp_path: Path):
    with _log(tmp_path, "float-first.wpilog", 47) as log:
        entry = wpilog.FloatLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(0.0, 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx(0.0)

    with _log(tmp_path, "float-duplicate.wpilog", 47) as log:
        entry = wpilog.FloatLogEntry(log, "a", 5)
        entry.update(0.0, 7)
        entry.update(0.0, 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx(0.0)

    with _log(tmp_path, "float-changed.wpilog", 55) as log:
        entry = wpilog.FloatLogEntry(log, "a", 5)
        entry.update(0.0, 7)
        entry.update(0.0, 8)
        entry.update(0.1, 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx(0.1)


def test_double_update(tmp_path: Path):
    with _log(tmp_path, "double-first.wpilog", 52) as log:
        entry = wpilog.DoubleLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(0.0, 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx(0.0)

    with _log(tmp_path, "double-duplicate.wpilog", 52) as log:
        entry = wpilog.DoubleLogEntry(log, "a", 5)
        entry.update(0.0, 7)
        entry.update(0.0, 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx(0.0)

    with _log(tmp_path, "double-changed.wpilog", 64) as log:
        entry = wpilog.DoubleLogEntry(log, "a", 5)
        entry.update(0.0, 7)
        entry.update(0.0, 8)
        entry.update(0.1, 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx(0.1)


def test_string_update(tmp_path: Path):
    with _log(tmp_path, "string-first.wpilog", 45) as log:
        entry = wpilog.StringLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update("x", 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == "x"

    with _log(tmp_path, "string-duplicate.wpilog", 45) as log:
        entry = wpilog.StringLogEntry(log, "a", 5)
        entry.update("x", 7)
        entry.update("x", 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == "x"

    with _log(tmp_path, "string-y.wpilog", 50) as log:
        entry = wpilog.StringLogEntry(log, "a", 5)
        entry.update("x", 7)
        entry.update("x", 8)
        entry.update("y", 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == "y"

    with _log(tmp_path, "string-yy.wpilog", 56) as log:
        entry = wpilog.StringLogEntry(log, "a", 5)
        entry.update("x", 7)
        entry.update("x", 8)
        entry.update("y", 9)
        entry.update("yy", 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == "yy"

    with _log(tmp_path, "string-empty.wpilog", 60) as log:
        entry = wpilog.StringLogEntry(log, "a", 5)
        entry.update("x", 7)
        entry.update("x", 8)
        entry.update("y", 9)
        entry.update("yy", 10)
        entry.update("", 11)
        assert entry.has_last_value()
        assert entry.get_last_value() == ""


def test_raw_append(tmp_path: Path):
    with _log(tmp_path, "raw-append.wpilog", 42) as log:
        entry = wpilog.RawLogEntry(log, "a", 5)
        entry.append(bytes([5]), 7)


def test_raw_update(tmp_path: Path):
    with _log(tmp_path, "raw-first.wpilog", 42) as log:
        entry = wpilog.RawLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(bytes([5]), 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == [5]

    with _log(tmp_path, "raw-duplicate.wpilog", 42) as log:
        entry = wpilog.RawLogEntry(log, "a", 5)
        entry.update(bytes([5]), 7)
        entry.update(bytes([5]), 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == [5]

    with _log(tmp_path, "raw-changed.wpilog", 47) as log:
        entry = wpilog.RawLogEntry(log, "a", 5)
        entry.update(bytes([5]), 7)
        entry.update(bytes([5]), 8)
        entry.update(bytes([6]), 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == [6]

    with _log(tmp_path, "raw-longer.wpilog", 53) as log:
        entry = wpilog.RawLogEntry(log, "a", 5)
        entry.update(bytes([5]), 7)
        entry.update(bytes([5]), 8)
        entry.update(bytes([6]), 9)
        entry.update(bytes([6, 6]), 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == [6, 6]

    with _log(tmp_path, "raw-empty.wpilog", 57) as log:
        entry = wpilog.RawLogEntry(log, "a", 5)
        entry.update(bytes([5]), 7)
        entry.update(bytes([5]), 8)
        entry.update(bytes([6]), 9)
        entry.update(bytes([6, 6]), 9)
        entry.update(b"", 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


@pytest.mark.parametrize(
    ("entry_cls", "value", "expected_empty_size", "expected_value_size", "next_value"),
    [
        (wpilog.BooleanArrayLogEntry, [], 47, 48, [False]),
        (wpilog.IntegerArrayLogEntry, [], 45, 53, [1]),
        (wpilog.DoubleArrayLogEntry, [], 46, 54, [1.0]),
        (wpilog.FloatArrayLogEntry, [], 45, 49, [1.0]),
        (wpilog.StringArrayLogEntry, [], 50, 55, ["x"]),
    ],
)
def test_array_append_empty_and_single_value(
    tmp_path: Path,
    entry_cls,
    value: list,
    expected_empty_size: int,
    expected_value_size: int,
    next_value: list,
):
    with _log(
        tmp_path, f"{entry_cls.__name__}-empty.wpilog", expected_empty_size
    ) as log:
        entry = entry_cls(log, "a", 5)
        entry.append(value, 7)

    with _log(
        tmp_path, f"{entry_cls.__name__}-value.wpilog", expected_value_size
    ) as log:
        entry = entry_cls(log, "a", 5)
        entry.append(next_value, 7)


def test_boolean_array_update(tmp_path: Path):
    with _log(tmp_path, "boolean-array-first.wpilog", 48) as log:
        entry = wpilog.BooleanArrayLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update([False], 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == [0]

    with _log(tmp_path, "boolean-array-duplicate.wpilog", 48) as log:
        entry = wpilog.BooleanArrayLogEntry(log, "a", 5)
        entry.update([False], 7)
        entry.update([False], 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == [0]

    with _log(tmp_path, "boolean-array-changed.wpilog", 53) as log:
        entry = wpilog.BooleanArrayLogEntry(log, "a", 5)
        entry.update([False], 7)
        entry.update([False], 8)
        entry.update([True], 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == [1]

    with _log(tmp_path, "boolean-array-empty.wpilog", 57) as log:
        entry = wpilog.BooleanArrayLogEntry(log, "a", 5)
        entry.update([False], 7)
        entry.update([False], 8)
        entry.update([True], 9)
        entry.update([], 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


def test_integer_array_update(tmp_path: Path):
    with _log(tmp_path, "integer-array-first.wpilog", 53) as log:
        entry = wpilog.IntegerArrayLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update([1], 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == [1]

    with _log(tmp_path, "integer-array-duplicate.wpilog", 53) as log:
        entry = wpilog.IntegerArrayLogEntry(log, "a", 5)
        entry.update([1], 7)
        entry.update([1], 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == [1]

    with _log(tmp_path, "integer-array-changed.wpilog", 65) as log:
        entry = wpilog.IntegerArrayLogEntry(log, "a", 5)
        entry.update([1], 7)
        entry.update([1], 8)
        entry.update([2], 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == [2]

    with _log(tmp_path, "integer-array-empty.wpilog", 69) as log:
        entry = wpilog.IntegerArrayLogEntry(log, "a", 5)
        entry.update([1], 7)
        entry.update([1], 8)
        entry.update([2], 9)
        entry.update([], 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


def test_double_array_update(tmp_path: Path):
    with _log(tmp_path, "double-array-first.wpilog", 54) as log:
        entry = wpilog.DoubleArrayLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update([1.0], 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == [1.0]

    with _log(tmp_path, "double-array-duplicate.wpilog", 54) as log:
        entry = wpilog.DoubleArrayLogEntry(log, "a", 5)
        entry.update([1.0], 7)
        entry.update([1.0], 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == [1.0]

    with _log(tmp_path, "double-array-changed.wpilog", 66) as log:
        entry = wpilog.DoubleArrayLogEntry(log, "a", 5)
        entry.update([1.0], 7)
        entry.update([1.0], 8)
        entry.update([2.0], 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == [2.0]

    with _log(tmp_path, "double-array-empty.wpilog", 70) as log:
        entry = wpilog.DoubleArrayLogEntry(log, "a", 5)
        entry.update([1.0], 7)
        entry.update([1.0], 8)
        entry.update([2.0], 9)
        entry.update([], 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


def test_float_array_update(tmp_path: Path):
    with _log(tmp_path, "float-array-first.wpilog", 49) as log:
        entry = wpilog.FloatArrayLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update([1.0], 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx([1.0])

    with _log(tmp_path, "float-array-duplicate.wpilog", 49) as log:
        entry = wpilog.FloatArrayLogEntry(log, "a", 5)
        entry.update([1.0], 7)
        entry.update([1.0], 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx([1.0])

    with _log(tmp_path, "float-array-changed.wpilog", 57) as log:
        entry = wpilog.FloatArrayLogEntry(log, "a", 5)
        entry.update([1.0], 7)
        entry.update([1.0], 8)
        entry.update([2.0], 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == pytest.approx([2.0])

    with _log(tmp_path, "float-array-empty.wpilog", 61) as log:
        entry = wpilog.FloatArrayLogEntry(log, "a", 5)
        entry.update([1.0], 7)
        entry.update([1.0], 8)
        entry.update([2.0], 9)
        entry.update([], 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


def test_string_array_update(tmp_path: Path):
    with _log(tmp_path, "string-array-first.wpilog", 55) as log:
        entry = wpilog.StringArrayLogEntry(log, "a", 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(["x"], 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == ["x"]

    with _log(tmp_path, "string-array-duplicate.wpilog", 55) as log:
        entry = wpilog.StringArrayLogEntry(log, "a", 5)
        entry.update(["x"], 7)
        entry.update(["x"], 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == ["x"]

    with _log(tmp_path, "string-array-changed.wpilog", 68) as log:
        entry = wpilog.StringArrayLogEntry(log, "a", 5)
        entry.update(["x"], 7)
        entry.update(["x"], 8)
        entry.update(["y"], 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == ["y"]

    with _log(tmp_path, "string-array-empty.wpilog", 76) as log:
        entry = wpilog.StringArrayLogEntry(log, "a", 5)
        entry.update(["x"], 7)
        entry.update(["x"], 8)
        entry.update(["y"], 9)
        entry.update([], 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


def test_struct_a_append(tmp_path: Path):
    path = tmp_path / "struct-a-append.wpilog"
    with wpilog.DataLogWriter(str(path)) as log:
        entry = wpilog.StructLogEntry(log, "a", ThingA, 5)
        entry.append(ThingA())
        entry.append(ThingA(), 7)
    assert path.stat().st_size > 0


def test_struct_update(tmp_path: Path):
    with _log(tmp_path, "struct-first.wpilog", 122) as log:
        entry = wpilog.StructLogEntry(log, "a", ThingA, 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update(ThingA(), 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == ThingA()

    with _log(tmp_path, "struct-duplicate.wpilog", 122) as log:
        entry = wpilog.StructLogEntry(log, "a", ThingA, 5)
        entry.update(ThingA(), 7)
        entry.update(ThingA(), 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == ThingA()

    with _log(tmp_path, "struct-changed.wpilog", 127) as log:
        entry = wpilog.StructLogEntry(log, "a", ThingA, 5)
        entry.update(ThingA(), 7)
        entry.update(ThingA(), 8)
        entry.update(ThingA(1), 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == ThingA(1)


def test_struct_array_a_append(tmp_path: Path):
    path = tmp_path / "struct-array-a-append.wpilog"
    with wpilog.DataLogWriter(str(path)) as log:
        entry = wpilog.StructArrayLogEntry(log, "a", ThingA, 5)
        entry.append([ThingA(), ThingA()])
        entry.append([ThingA(), ThingA()], 7)
    assert path.stat().st_size > 0


def test_struct_array_update(tmp_path: Path):
    with _log(tmp_path, "struct-array-first.wpilog", 125) as log:
        entry = wpilog.StructArrayLogEntry(log, "a", ThingA, 5)
        assert not entry.has_last_value()
        assert entry.get_last_value() is None
        entry.update([ThingA(), ThingA(1)], 7)
        assert entry.has_last_value()
        assert entry.get_last_value() == [ThingA(), ThingA(1)]

    with _log(tmp_path, "struct-array-duplicate.wpilog", 125) as log:
        entry = wpilog.StructArrayLogEntry(log, "a", ThingA, 5)
        entry.update([ThingA(), ThingA(1)], 7)
        entry.update([ThingA(), ThingA(1)], 8)
        assert entry.has_last_value()
        assert entry.get_last_value() == [ThingA(), ThingA(1)]

    with _log(tmp_path, "struct-array-changed.wpilog", 131) as log:
        entry = wpilog.StructArrayLogEntry(log, "a", ThingA, 5)
        entry.update([ThingA(), ThingA(1)], 7)
        entry.update([ThingA(), ThingA(1)], 8)
        entry.update([ThingA(), ThingA(2)], 9)
        assert entry.has_last_value()
        assert entry.get_last_value() == [ThingA(), ThingA(2)]

    with _log(tmp_path, "struct-array-empty.wpilog", 135) as log:
        entry = wpilog.StructArrayLogEntry(log, "a", ThingA, 5)
        entry.update([ThingA(), ThingA(1)], 7)
        entry.update([ThingA(), ThingA(1)], 8)
        entry.update([ThingA(), ThingA(2)], 9)
        entry.update([], 10)
        assert entry.has_last_value()
        assert entry.get_last_value() == []


def test_struct_fixed_array_equivalent(tmp_path: Path):
    path = tmp_path / "struct-fixed-array-equivalent.wpilog"
    with wpilog.DataLogWriter(str(path)) as log:
        entry = wpilog.StructLogEntry(log, "a", ThingArray2, 5)
        value = ThingArray2((ThingA(), ThingA()))
        entry.append(value)
        entry.append(value, 7)
    assert path.stat().st_size > 0
