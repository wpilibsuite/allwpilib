import weakref

import pytest

from ntcore import EventFlags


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
