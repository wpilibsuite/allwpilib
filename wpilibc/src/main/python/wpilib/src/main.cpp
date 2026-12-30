
#include "semiwrap_init.wpilib._wpilib.hpp"
#include "wpi/system/Tracer.hpp"
#include "wpi/system/Watchdog.hpp"

SEMIWRAP_PYBIND11_MODULE(m) {
  initWrapper(m);

  // Watchdog callbacks and Driver Station output can both need the GIL.
  // Stop their threads before the interpreter starts finalizing.
  py::module_::import("atexit").attr("register")(py::cpp_function(
      [] {
        wpi::impl::ShutdownWatchdogs();
        wpi::impl::ShutdownEpochReporter();
      },
      release_gil()));
}
