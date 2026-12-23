
#include "semiwrap_init.wpilib._wpilib.hpp"
#include "wpi/system/Watchdog.hpp"

SEMIWRAP_PYBIND11_MODULE(m) {
  initWrapper(m);

  // Callbacks that need the GIL can't finish once the interpreter starts
  // finalizing, so stop them in an atexit handler, which runs before that.
  py::module_::import("atexit").attr("register")(
      py::cpp_function(&wpi::impl::ShutdownWatchdogs, release_gil()));
}
