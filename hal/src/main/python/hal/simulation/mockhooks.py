import time

from ._simulation import is_program_start_ready


def wait_for_program_start(
    timeout: float | None = None,
    delta: float = 0.001,
    wait_for_first_notifier: bool = True,
):
    """
    Waits for the robot program to report that it started.

    Uses the same startup condition as HALSIM_WaitForProgramStart. Polling
    on the calling thread keeps the wait interruptible and leaves no native
    waiter running after a timeout.

    :param timeout: Amount of time to wait
    :param delta:   Amount of time to sleep between checks
    :param wait_for_first_notifier: Wait for the first notifier alarm to be armed
    """

    deadline = time.monotonic() + timeout if timeout and timeout > 0 else None
    while not is_program_start_ready(wait_for_first_notifier):
        delay = delta
        if deadline is not None:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("Program did not start")
            delay = min(delay, remaining)
        time.sleep(max(0.0, delay))
