import pytest

import hal
import hal.simulation as halsim

# HALSIM_GetNextNotifierTimeout returns int64 max when no alarm is armed.
NO_ALARM = 0x7FFFFFFFFFFFFFFF


@pytest.fixture
def program_start_sim():
    paused_before = halsim.is_timing_paused()
    started_before = halsim.get_program_started()
    if not paused_before:
        halsim.pause_timing()
    halsim.set_program_started(False)
    try:
        yield
    finally:
        halsim.set_program_started(started_before)
        if not paused_before:
            halsim.resume_timing()


def test_wait_for_program_start_ignores_stale_notifier(program_start_sim):
    """Only an alarm armed after program start can satisfy the default wait."""
    notifier = None
    try:
        notifier, status = hal.create_notifier()
        assert status == 0
        # Far-future relative alarm; timing is paused so it will not fire.
        assert hal.set_notifier_alarm(notifier, 10_000_000_000, 0, False, True) == 0
        assert halsim.get_next_notifier_timeout() != NO_ALARM
        assert not halsim.is_program_start_ready(False)

        # Snapshots the alarm-set count, including the stale alarm above.
        halsim.set_program_started(True)
        assert not halsim.is_program_start_ready()
        halsim.wait_for_program_start(timeout=30, wait_for_first_notifier=False)
        with pytest.raises(TimeoutError):
            halsim.wait_for_program_start(timeout=0.01)

        # An alarm set after program start should unblock the wait.
        assert hal.set_notifier_alarm(notifier, 20_000_000_000, 0, False, True) == 0
        assert halsim.is_program_start_ready()
        halsim.wait_for_program_start(timeout=30)
    finally:
        if notifier is not None:
            hal.destroy_notifier(notifier)
