import subprocess
import sys
import textwrap

import pytest

import hal
import hal.simulation


@pytest.mark.parametrize("action", ["cancel", "drop"])
def test_periodic_callback_cancellation_releases_gil(action):
    # Run in a subprocess so a GIL deadlock cannot hang the test runner.
    code = textwrap.dedent("""
        import faulthandler
        import sys
        import threading

        # Dump both Python stacks before the parent's 60-second timeout.
        faulthandler.dump_traceback_later(45)

        import hal
        import hal.simulation

        cancel = sys.argv[1] == "cancel"
        entered = threading.Event()
        resume = threading.Event()
        completed = []

        def callback():
            if threading.current_thread() is worker:
                entered.set()
                resume.wait()
            else:
                resume.set()
            if cancel:
                handle.cancel()
            completed.append(True)

        handle = hal.simulation.register_sim_periodic_before_callback(callback)
        worker = threading.Thread(target=hal.sim_periodic_before)
        worker.start()
        entered.wait()
        if cancel:
            # Both invocations cancel themselves while the other is still active.
            hal.sim_periodic_before()
        else:
            # Dropping the last reference also cancels the callback.
            resume.set()
            del handle
            assert len(completed) == 1
        worker.join()
        hal.sim_periodic_before()
        assert len(completed) == (2 if cancel else 1)
        """)
    subprocess.run([sys.executable, "-c", code, action], check=True, timeout=60)


def test_value_changed_callback():

    recv: tuple[bool, str, int] | None = None

    def created_cb(
        name: str, handle: int, direction: hal.SimValueDirection, value: hal.Value
    ):
        nonlocal recv
        recv = (True, name, value.value)

    def cb(name: str, handle: int, direction: hal.SimValueDirection, value: hal.Value):
        nonlocal recv
        recv = (False, name, value.value)

    dev = hal.SimDevice("simd")

    # Must keep the returned value alive or the callback will be unregistered
    devunused = hal.simulation.register_sim_value_created_callback(
        dev, created_cb, True
    )
    assert recv is None

    val = dev.create_int("answer", hal.SimDevice.Direction.INPUT, 42)

    assert recv == (True, "answer", 42)
    recv = None

    # Must keep the returned value alive or the callback will be unregistered
    unused = hal.simulation.register_sim_value_changed_callback(val, cb, True)

    assert recv == (False, "answer", 42)
    recv = None

    val.set(84)

    assert recv == (False, "answer", 84)
    recv = None


def test_reset_global_handles_snake_case():
    hal.simulation.reset_global_handles()
    assert not hasattr(hal.simulation, "resetGlobalHandles")
