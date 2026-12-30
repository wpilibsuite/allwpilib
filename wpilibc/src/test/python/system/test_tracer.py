import io
import queue
import subprocess
import sys
import textwrap
import threading

import pytest

from wpilib import Tracer
from wpilib.simulation import pause_timing, resume_timing, step_timing


@pytest.fixture(autouse=True)
def tracer_setup():
    pause_timing()
    step_timing(1.1)
    yield
    resume_timing()


def test_print_epochs_shares_rate_limit_with_get_epochs(monkeypatch):
    reports = queue.Queue()

    class Output(io.StringIO):
        def write(self, message):
            if "TracerTest" in message:
                reports.put((threading.get_ident(), message))
            return super().write(message)

    monkeypatch.setattr(sys, "stderr", Output())
    tracer = Tracer()
    step_timing(0.25)
    tracer.add_epoch("TracerTestSync")
    assert tracer.get_epochs() == "\tTracerTestSync: 0.250000s\n"
    tracer.print_epochs()

    tracer.clear_epochs()
    step_timing(1.25)
    tracer.add_epoch("TracerTestAsync")
    tracer.print_epochs()
    assert tracer.get_epochs() == ""
    tracer.clear_epochs()
    worker, message = reports.get(timeout=5)
    assert worker != threading.get_ident()
    assert "\tTracerTestAsync: 1.250000s\n" in message


def test_shutdown_during_report():
    # Run a real interpreter shutdown with a report waiting to reacquire the GIL.
    code = textwrap.dedent("""
        import atexit
        import io
        import sys
        import threading

        started = threading.Event()
        release = threading.Event()
        done = threading.Event()
        atexit.register(lambda: print("report finished", done.is_set()))

        from wpilib import Tracer
        from wpilib.simulation import pause_timing, step_timing

        # atexit runs these handlers in reverse registration order, with
        # WPILib's shutdown handler between release and the check above.
        atexit.register(release.set)

        class Output(io.StringIO):
            def write(self, message):
                if "TracerTestExit" in message:
                    started.set()
                    if release.wait(5):
                        done.set()
                return super().write(message)

        pause_timing()
        step_timing(1.1)
        sys.stderr = Output()
        tracer = Tracer()
        tracer.add_epoch("TracerTestExit")
        tracer.print_epochs()
        assert started.wait(5)
        """)
    result = subprocess.run(
        [sys.executable, "-c", code],
        check=True,
        timeout=15,
        capture_output=True,
        text=True,
    )
    assert "report finished True" in result.stdout


def test_hal_shutdown_from_report():
    # Exercise shutdown from the output hook while another thread also joins it.
    code = textwrap.dedent("""
        import hal
        import io
        import sys
        import threading

        from wpilib import Tracer
        from wpilib.simulation import pause_timing, step_timing

        started = threading.Event()
        release = threading.Event()
        stopping = threading.Event()
        done = threading.Event()

        class Output(io.StringIO):
            def write(self, message):
                if "TracerTestHalShutdown" in message:
                    started.set()
                    assert release.wait(5)
                    hal.shutdown()
                    done.set()
                return super().write(message)

        pause_timing()
        step_timing(1.1)
        sys.stderr = Output()
        tracer = Tracer()
        tracer.add_epoch("TracerTestHalShutdown")
        tracer.print_epochs()
        assert started.wait(5)

        def shutdown():
            stopping.set()
            hal.shutdown()

        thread = threading.Thread(target=shutdown)
        thread.start()
        assert stopping.wait(5)
        release.set()
        thread.join(5)
        assert not thread.is_alive()
        assert done.is_set()
        hal.shutdown()
        print("report shutdown finished")
        """)
    result = subprocess.run(
        [sys.executable, "-c", code],
        check=True,
        timeout=15,
        capture_output=True,
        text=True,
    )
    assert "report shutdown finished" in result.stdout
