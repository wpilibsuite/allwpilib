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
    _assert_clean_shutdown(code)


def test_warning_handler_reinstalled_by_finalizer():
    code = textwrap.dedent("""
        from tunables import TunableRegistry as registry

        warnings = []

        class Handler:
            def __call__(self, msg):
                pass

            # Keep the setter available even when module globals are cleared.
            def __del__(self, install=registry.set_report_warning):
                install(lambda msg: warnings.append(msg))

        # Replacement during normal cleanup must still work.
        registry.set_report_warning(Handler())
        registry.set_report_warning(None)
        registry.report_warning("replacement")
        assert warnings == ["replacement"]

        # Repeat the replacement attempt during interpreter shutdown.
        registry.set_report_warning(Handler())
        """)
    _assert_clean_shutdown(code)


def _assert_clean_shutdown(code):
    result = subprocess.run(
        [sys.executable, "-c", code],
        capture_output=True,
        text=True,
        timeout=30,
    )

    assert result.returncode == 0, result.stdout + result.stderr
    assert result.stderr == ""
