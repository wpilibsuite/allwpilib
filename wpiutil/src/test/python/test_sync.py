import threading
from concurrent.futures import ThreadPoolExecutor

from wpiutil import sync


def test_destroyed_event_stays_invalid_after_wait():
    event = sync.make_event(False, False)
    started = threading.Event()

    def wait():
        started.set()
        return sync.wait_for_object(event, 2.0)

    with ThreadPoolExecutor(max_workers=1) as executor:
        waiter = executor.submit(wait)
        started.wait()
        sync.destroy_event(event)
        assert waiter.result() == (False, False)

    assert sync.wait_for_object(event, 0) == (False, False)
