import weakref
from threading import Semaphore

import pytest

from ntcore import EventFlags


@pytest.mark.parametrize("timeout", [0, 0.01])
def test_retry_after_drain_timeout(nt, timeout):
    entry = nt.get_entry("/retry")
    entered = Semaphore(0)
    resume = Semaphore(0)

    def callback(event):
        entered.release()
        resume.acquire(timeout=5)

    nt.add_listener(entry, EventFlags.VALUE_LOCAL, callback)
    try:
        entry.set_double(1)
        assert entered.acquire(timeout=2)
        assert not nt.wait_for_listener_queue(timeout)

        # Callback 3 starts after the worker acknowledges the timed-out
        # request with callback 2.
        for value in (2, 3):
            entry.set_double(value)
            resume.release()
            assert entered.acquire(timeout=2)

        entry.set_double(4)
        assert not nt.wait_for_listener_queue(0.01)
    finally:
        resume.release(2)
    assert nt.wait_for_listener_queue(2.0)
    assert entered.acquire(blocking=False)


@pytest.mark.parametrize("remove_self", [False, True])
def test_listener_cleanup_can_remove_another_listener(nt, remove_self):
    first = nt.get_entry("/first")
    second = nt.get_entry("/second")
    calls = []
    other = nt.add_listener(second, EventFlags.VALUE_LOCAL, calls.append)

    def callback(event):
        nt.remove_listener(event.listener)

    # The last reference to the Python callback is held by ntcore.
    cleanup = weakref.finalize(callback, nt.remove_listener, other)
    listener = nt.add_listener(first, EventFlags.VALUE_LOCAL, callback)
    del callback

    if remove_self:
        first.set_string("trigger")
    else:
        nt.remove_listener(listener)

    assert nt.wait_for_listener_queue(2.0)
    assert not cleanup.alive
    second.set_string("after removal")
    assert nt.wait_for_listener_queue(2.0)
    assert not calls
