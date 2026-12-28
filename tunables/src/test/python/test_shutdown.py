import subprocess
import sys
import textwrap

import pytest


@pytest.mark.parametrize("reset", [False, True], ids=["installed", "after-reset"])
def test_warning_handler_is_released_before_python_shutdown(reset):
    # A subprocess avoids fixture cleanup hiding native references at shutdown.
    code = textwrap.dedent("""
        import tunables

        tunables.TunableRegistry.set_report_warning(lambda msg: None)
        """)
    if reset:
        code += "\ntunables.TunableRegistry.reset()"

    result = subprocess.run(
        [sys.executable, "-c", code],
        capture_output=True,
        text=True,
        timeout=30,
    )

    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stderr == ""
