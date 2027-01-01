#include "TunableRegistryFunctions.h"

#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>

#include <gilsafe_object.h>

#include "PyTunable.h"
#include "TunableStorage.h"
#include "wpi/tunables/ComplexTunable.hpp"
#include "wpi/tunables/TunableRegistry.hpp"
#include "wpi/tunables/Tunables.hpp"
#include "wpi/util/detail/WaitSignal.hpp"

namespace py = pybind11;

namespace wpi::tunables::python {

UpdateMutexContext::UpdateMutexContext() = default;

UpdateMutexContext::~UpdateMutexContext() {
  std::unique_lock<wpi::util::recursive_mutex> ownedLock;
  {
    std::scoped_lock stateLock{m_stateMutex};
    if (m_state != State::kEntered) {
      return;
    }

    if (m_ownerThread == std::this_thread::get_id()) {
      ownedLock = std::move(m_lock);
    } else {
      // Python entry retains the wrapper, so only defensive C++ misuse can
      // reach this path. Abandon the lock rather than unlocking a recursive
      // mutex from a nonowner thread, which would be undefined behavior.
      m_lock.release();
    }
    m_ownerThread = {};
    m_state = State::kIdle;
  }

  if (ownedLock.owns_lock()) {
    ownedLock.unlock();
  }
}

void UpdateMutexContext::Enter(py::object self) {
  {
    std::scoped_lock stateLock{m_stateMutex};
    if (m_state != State::kIdle) {
      throw std::runtime_error("update mutex context is already entered");
    }
    m_state = State::kEntering;
  }

  std::unique_lock lock{wpi::tunables::TunableRegistry::GetUpdateMutex(),
                        std::defer_lock};
  try {
    {
      // Signal while holding the GIL so the Python owner cannot exit early.
      wpi::util::detail::SignalWait();
      py::gil_scoped_release release;
      lock.lock();
    }

    std::scoped_lock stateLock{m_stateMutex};
    m_lock = std::move(lock);
    m_ownerThread = std::this_thread::get_id();
    m_retainedSelf = std::move(self);
    m_state = State::kEntered;
  } catch (...) {
    std::scoped_lock stateLock{m_stateMutex};
    if (m_state == State::kEntering) {
      m_state = State::kIdle;
    }
    throw;
  }
}

void UpdateMutexContext::Exit() {
  std::unique_lock<wpi::util::recursive_mutex> ownedLock;
  py::object retainedSelf;
  {
    std::scoped_lock stateLock{m_stateMutex};
    if (m_state == State::kEntering) {
      throw std::runtime_error("update mutex context is being entered");
    }
    if (m_state != State::kEntered) {
      throw std::runtime_error("update mutex context is not entered");
    }
    if (m_ownerThread != std::this_thread::get_id()) {
      throw std::runtime_error(
          "update mutex context must exit on its owning thread");
    }

    ownedLock = std::move(m_lock);
    retainedSelf = std::move(m_retainedSelf);
    m_ownerThread = {};
    m_state = State::kIdle;
  }

  ownedLock.unlock();
}

void SetReportWarning(std::optional<ReportWarningCallback> callback) {
  if (!callback) {
    wpi::tunables::TunableRegistry::SetReportWarning(nullptr);
    return;
  }
  // Prevent __del__ from installing a new handler during module cleanup.
  if (Py_IsFinalizing()) {
    return;
  }

  auto callbackOwner = std::shared_ptr<ReportWarningCallback>{
      new ReportWarningCallback{std::move(*callback)},
      [](ReportWarningCallback* callback) {
        py::gil_scoped_acquire gil;
        delete callback;
      }};
  wpi::tunables::TunableRegistry::SetReportWarning(
      [callbackOwner](std::string_view message) {
        py::gil_scoped_acquire gil;
        (*callbackOwner)(message);
      });
}

void RegisterBackend(std::string_view prefix,
                     std::shared_ptr<wpi::tunables::TunableBackend> backend) {
  std::string prefixString{prefix};
  py::gil_scoped_release release;
  wpi::tunables::TunableRegistry::RegisterBackend(prefixString,
                                                  std::move(backend));
}

wpi::tunables::TunableTable GetRegistryTable(std::string_view path) {
  return wpi::tunables::GetTable(path);
}

std::string NormalizeName(std::string_view path) {
  return NormalizePath(path);
}

uint64_t GetTuneRevision(py::handle value) {
  if (py::isinstance<PyTunable>(value)) {
    auto tunable = value.cast<std::shared_ptr<PyTunable>>();
    return wpi::tunables::TunableRegistry::GetTuneRevision(tunable->GetBase());
  }
  if (py::isinstance<wpi::tunables::ComplexTunable>(value)) {
    auto& tunable = value.cast<wpi::tunables::ComplexTunable&>();
    return wpi::tunables::TunableRegistry::GetTuneRevision(tunable);
  }
  if (auto revision = GetRetainedTuneRevision(value)) {
    return *revision;
  }
  if (py::hasattr(value, "publish_tunable")) {
    return 0;
  }
  throw py::type_error("value must be a tunables.Tunable or ComplexTunable");
}

void Remove(RemovableValue value) {
  if (py::isinstance<py::str>(value)) {
    RemovePath(value.cast<std::string>());
  } else {
    RemoveValue(value);
  }
}

void Update() {
  // As in Enter(), the owner needs the GIL to release the update mutex.
  wpi::util::detail::SignalWait();
  py::gil_scoped_release release;
  wpi::tunables::TunableRegistry::Update();
}

std::unique_ptr<UpdateMutexContext> MakeUpdateMutexContext() {
  return std::make_unique<UpdateMutexContext>();
}

void Reset() {
  ClearValues();
  {
    py::gil_scoped_release release;
    wpi::tunables::TunableRegistry::Reset();
  }
  RegisterPreUpdateCallback();
}

}  // namespace wpi::tunables::python
