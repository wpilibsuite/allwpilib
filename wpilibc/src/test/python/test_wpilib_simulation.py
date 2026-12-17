import subprocess
import sys
import textwrap

import wpilib.simulation


def test_wpilib_simulation():
    pass


def test_callback_store_destruction_releases_gil():
    # Isolate a potential GIL deadlock from the test runner.
    code = textwrap.dedent("""
        import threading
        from wpilib.simulation import DIOSim

        dio = DIOSim(0)
        dio.set_value(True)
        entered = threading.Event()
        resume = threading.Event()
        completed = []

        def callback(name, value):
            entered.set()
            resume.wait()
            completed.append(True)

        store = dio.register_value_callback(callback, False)
        worker = threading.Thread(target=dio.set_value, args=(False,))
        worker.start()
        assert entered.wait(2)
        resume.set()
        del store
        assert len(completed) == 1
        worker.join()
        dio.set_value(True)
        assert len(completed) == 1
        """)
    subprocess.run([sys.executable, "-c", code], check=True, timeout=10)


def test_addressableled_sim():
    led = wpilib.AddressableLED(0)
    sim = wpilib.simulation.AddressableLEDSim(led)
    assert not sim.get_start()
    led.set_start(1)
    assert sim.get_start()

    data = [
        wpilib.AddressableLED.LEDData(1, 2, 3),
        wpilib.AddressableLED.LEDData(4, 5, 6),
    ]

    led.set_length(len(data))
    led.set_data(data)
    assert sim.get_data() == data

    led.set_start(0)
    assert not sim.get_start()
