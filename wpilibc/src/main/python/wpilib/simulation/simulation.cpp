
#include "semiwrap_init.wpilib.simulation._simulation.hpp"
#include "wpi/simulation/CallbackStore.hpp"

#ifndef __FIRST_SYSTEMCORE__

namespace wpi::impl {
void ResetMotorSafety();
}  // namespace wpi::impl

void resetWpilibSimulationData() {
  wpi::impl::ResetMotorSafety();
}

void resetMotorSafety() {
  wpi::impl::ResetMotorSafety();
}

#else
void resetWpilibSimulationData() {}
void resetMotorSafety() {}
#endif

SEMIWRAP_PYBIND11_MODULE(m) {
  // The destructor waits for callbacks that may still need to acquire the GIL.
  py::class_<wpi::sim::CallbackStore, py::smart_holder>(
      m, "CallbackStore", py::release_gil_before_calling_cpp_dtor(),
      "Manages one simulation callback. Concurrent updates can call the "
      "callback\non different threads. Destroying the store unregisters the "
      "callback and\nwaits for calls on other threads. A callback can destroy "
      "its own store.")
      .def("set_uid", &wpi::sim::CallbackStore::SetUid, py::arg("uid"),
           release_gil());

  initWrapper(m);

  m.def("_reset_wpilib_simulation_data", &resetWpilibSimulationData,
        release_gil());
  m.def("_reset_motor_safety", &resetMotorSafety, release_gil());
}
