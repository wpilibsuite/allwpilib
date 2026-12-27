
#include <pybind11/functional.h>

#include "semiwrap_init.hal.simulation._simulation.hpp"
#include "sim_cb.h"
#include "sim_value_cb.h"

void HALSIM_ResetGlobalHandles();

SEMIWRAP_PYBIND11_MODULE(m) {
  // Explicit cancellation and destruction can both wait for a Python callback
  // on another thread that needs the GIL to finish.
  py::class_<SimCB> cls_SimCB(m, "SimCB",
                              py::release_gil_before_calling_cpp_dtor());
  cls_SimCB.doc() = "Simulation callback handle";
  cls_SimCB.def("cancel", &SimCB::Cancel, release_gil(),
                py::doc("Cancel the callback"));

  py::class_<SimValueCB> cls_SimValueCB(m, "SimValueCB");
  cls_SimValueCB.doc() = "Simulation callback handle";
  cls_SimValueCB.def("cancel", &SimValueCB::Cancel,
                     py::doc("Cancel the callback"));

  initWrapper(m);

  m.def(
      "reset_global_handles",
      []() {
#ifndef __FIRST_SYSTEMCORE__
        HALSIM_ResetGlobalHandles();
#endif
      },
      release_gil());
}
