import functools
import io
import subprocess
import sys
import textwrap
import threading
import weakref

import pytest

import hal
import hal.simulation as halsim
from wpilib import Watchdog
from wpilib.simulation import (
    pause_timing,
    resume_timing,
    step_timing,
    step_timing_async,
)


@pytest.fixture(autouse=True)
def watchdog_setup():
    pause_timing()
    yield
    resume_timing()


def test_enable_disable():
    counter = 0

    def on_expire() -> None:
        nonlocal counter
        counter += 1

    watchdog = Watchdog(0.4, on_expire)

    # Run 1: disable before timeout
    watchdog.enable()
    step_timing(0.2)
    watchdog.disable()
    assert counter == 0

    # Run 2: step past timeout
    counter = 0
    watchdog.enable()
    step_timing(0.4)
    watchdog.disable()
    assert counter == 1

    # Run 3: step well past timeout, only triggers once
    counter = 0
    watchdog.enable()
    step_timing(1.0)
    watchdog.disable()
    assert counter == 1


def step_to_large_clock():
    # An odd nanosecond count of at least 2^53. Seconds in a float can't
    # represent it, so it catches rounding from converting timestamps through
    # seconds.
    now = hal.get_monotonic_time()
    target = max(now, 1 << 53) | 1
    halsim.step_timing(target - now)


def test_large_clock():
    step_to_large_clock()

    counter = 0

    def on_expire() -> None:
        nonlocal counter
        counter += 1

    watchdog = Watchdog(0.4, on_expire)

    watchdog.enable()
    halsim.step_timing(399_999_999)
    assert counter == 0
    halsim.step_timing(1)
    assert counter == 1

    counter = 0
    watchdog.set_timeout(0.4)
    halsim.step_timing(200_000_000)
    assert watchdog.get_time() == pytest.approx(0.2, abs=1e-10)
    halsim.step_timing(199_999_999)
    assert counter == 0
    halsim.step_timing(1)
    assert counter == 1

    watchdog.disable()


def test_reset():
    counter = 0

    def on_expire() -> None:
        nonlocal counter
        counter += 1

    watchdog = Watchdog(0.4, on_expire)

    watchdog.enable()
    step_timing(0.2)
    watchdog.reset()
    step_timing(0.2)
    watchdog.disable()

    assert counter == 0


def test_set_timeout():
    counter = 0

    def on_expire() -> None:
        nonlocal counter
        counter += 1

    watchdog = Watchdog(1.0, on_expire)

    watchdog.enable()
    step_timing(0.2)
    watchdog.set_timeout(0.2)

    assert watchdog.get_timeout() == pytest.approx(0.2)
    assert counter == 0

    step_timing(0.3)
    watchdog.disable()

    assert counter == 1


def test_is_expired():
    watchdog = Watchdog(0.2, lambda: None)
    assert not watchdog.is_expired()
    watchdog.enable()

    assert not watchdog.is_expired()
    step_timing(0.3)
    assert watchdog.is_expired()

    watchdog.disable()
    assert watchdog.is_expired()

    watchdog.reset()
    assert not watchdog.is_expired()


def test_epochs():
    counter = 0

    def on_expire() -> None:
        nonlocal counter
        counter += 1

    watchdog = Watchdog(0.4, on_expire)

    # Run 1: under timeout with epochs
    watchdog.enable()
    watchdog.add_epoch("Epoch 1")
    step_timing(0.1)
    watchdog.add_epoch("Epoch 2")
    step_timing(0.1)
    watchdog.add_epoch("Epoch 3")
    watchdog.disable()
    assert counter == 0

    # Run 2: reset mid-run keeps under timeout
    watchdog.enable()
    watchdog.add_epoch("Epoch 1")
    step_timing(0.2)
    watchdog.reset()
    step_timing(0.2)
    watchdog.add_epoch("Epoch 2")
    watchdog.disable()
    assert counter == 0


def test_multi_watchdog():
    counter1 = 0
    counter2 = 0

    def on_expire1() -> None:
        nonlocal counter1
        counter1 += 1

    def on_expire2() -> None:
        nonlocal counter2
        counter2 += 1

    watchdog1 = Watchdog(0.2, on_expire1)
    watchdog2 = Watchdog(0.6, on_expire2)

    watchdog2.enable()
    step_timing(0.25)
    assert counter1 == 0
    assert counter2 == 0

    # watchdog1 enabled later but has shorter timeout — expires first
    watchdog1.enable()
    step_timing(0.25)
    watchdog1.disable()
    watchdog2.disable()

    assert counter1 == 1
    assert counter2 == 0


def test_rearm_during_timeout_reporting(monkeypatch):
    step_timing(1.1)
    reporting = threading.Event()
    release = threading.Event()
    finished = False

    class BlockingOutput(io.StringIO):
        def write(self, message):
            nonlocal finished
            if "Watchdog not fed within 0.123000s" in message:
                reporting.set()
                finished = release.wait(5)
            return super().write(message)

    monkeypatch.setattr(sys, "stderr", BlockingOutput())
    expired = threading.Event()
    watchdog = Watchdog(0.123, expired.set)
    watchdog.enable()
    step_timing_async(0.123)
    try:
        assert reporting.wait(5)
        assert expired.is_set()
        watchdog.disable()
        assert watchdog.is_expired()
        watchdog.set_timeout(0.2)
        assert not watchdog.is_expired()
    finally:
        release.set()
        step_timing(0)
    assert finished
    expired.clear()
    step_timing(0.2)
    assert expired.is_set()


def test_callback_failure_preserves_timeout_warning(capsys):
    step_timing(1.1)

    def on_expire():
        raise ValueError("test callback failure")

    fired = threading.Event()
    first = Watchdog(0.1, on_expire)
    second = Watchdog(0.2, fired.set)
    second.suppress_timeout_message(True)
    first.enable()
    second.enable()
    step_timing(0.2)

    assert first.is_expired()
    assert fired.is_set()
    output = capsys.readouterr().err
    assert "Unhandled exception in Watchdog callback" in output
    assert "ValueError: test callback failure" in output
    assert "on_expire" in output
    assert output.count("Watchdog not fed within 0.100000s") == 1


def test_expire_during_exit():
    # Isolate a potential hang while the interpreter finalizes from the test
    # runner.
    code = textwrap.dedent("""
        import time
        from wpilib import Watchdog

        from wpilib.simulation import pause_timing, step_timing

        class Teardown:
            def __init__(self, watchdog):
                self.watchdog = watchdog

            def __del__(self, step=step_timing):
                # Keep the watchdog alive until it expires during finalization.
                step(0.1)

        pause_timing()
        # A builtin callback doesn't form a reference cycle, which would prevent
        # the watchdog from being destroyed
        watchdog = Watchdog(0.05, time.perf_counter)
        watchdog.enable()
        teardown = Teardown(watchdog)
        """)
    subprocess.run([sys.executable, "-c", code], check=True, timeout=60)


def test_disable_with_pending_alarm():
    calls = 0

    def on_expire():
        nonlocal calls
        calls += 1

    other = Watchdog(1.0, lambda: None)
    watchdog = Watchdog(0.2, on_expire)
    watchdog.suppress_timeout_message(True)

    # Race the scheduler for the queue lock after signaling the shared notifier.
    for expected in range(1, 51):
        other.enable()
        watchdog.enable()
        step_timing_async(0.2)
        other.disable()
        # Wait for the pending alarm without triggering a replacement alarm.
        step_timing(0)
        assert calls == expected


def test_destroy_during_callback():
    started = threading.Event()
    destroy_returned = threading.Event()
    returned_early = None

    def on_expire():
        nonlocal returned_early
        started.set()
        # Give destruction a chance to return early without blocking it forever.
        returned_early = destroy_returned.wait(0.05)

    watchdog = Watchdog(0.4, on_expire)
    watchdog.suppress_timeout_message(True)
    watchdog.enable()
    step_timing_async(0.4)
    assert started.wait(5)
    watchdog = None
    destroy_returned.set()
    assert returned_early is False


def test_destroy_from_callback():
    watchdog = None
    other = Watchdog(1.0, lambda: None)
    step_returned = threading.Event()
    returned_early = None
    alive_during_callback = False

    def on_expire():
        nonlocal watchdog, returned_early, alive_during_callback
        watchdog = None
        alive_during_callback = lifetime() is not None
        other.disable()
        # Updating the queue must not let step_timing finish mid-callback.
        returned_early = step_returned.wait(0.05)

    # Track a wrapper that the running Python frame doesn't keep alive via self.
    callback = functools.partial(on_expire)
    lifetime = weakref.ref(callback)
    watchdog = Watchdog(0.4, callback)
    del callback
    watchdog.suppress_timeout_message(True)
    other.enable()
    watchdog.enable()
    step_timing(0.4)
    step_returned.set()

    assert returned_early is False
    assert watchdog is None
    assert alive_during_callback
    assert lifetime() is None


def test_destroy_replacement_during_callback():
    replaced = threading.Event()
    destroyed = threading.Event()
    destroyed_while_running = False
    watchdog = None

    def on_expire():
        nonlocal watchdog, destroyed_while_running
        watchdog = None
        watchdog = Watchdog(1.0, lambda: None)
        replaced.set()
        destroyed_while_running = destroyed.wait(0.1)

    watchdog = Watchdog(0.2, on_expire)
    watchdog.suppress_timeout_message(True)
    watchdog.enable()
    step_timing_async(0.2)
    assert replaced.wait(5)

    # The replacement has a different callback and must not wait for this one.
    watchdog = None
    destroyed.set()
    step_timing(0)
    assert destroyed_while_running


def test_mutable_callback_state():
    class Callback:
        count = 0

        def __call__(self):
            self.count += 1

    callback = Callback()
    watchdog = Watchdog(0.4, callback)
    watchdog.suppress_timeout_message(True)

    for expected in range(1, 4):
        watchdog.enable()
        step_timing(0.4)
        assert callback.count == expected
