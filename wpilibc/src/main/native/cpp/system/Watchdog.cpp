// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/system/Watchdog.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <memory>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "wpi/hal/HAL.h"
#include "wpi/hal/Notifier.hpp"
#include "wpi/system/Errors.hpp"
#include "wpi/util/Synchronization.h"
#include "wpi/util/detail/WaitSignal.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/priority_queue.hpp"

using namespace wpi;

static std::chrono::nanoseconds GetMonotonicTime() {
  return std::chrono::nanoseconds{HAL_GetMonotonicTime()};
}

static std::chrono::nanoseconds ToNanoseconds(wpi::units::second_t time) {
  return std::chrono::round<std::chrono::nanoseconds>(
      std::chrono::duration<double>{time.value()});
}

static void ReportCallbackFailure(const std::exception_ptr& failure) {
  try {
    std::rethrow_exception(failure);
  } catch (const RuntimeError& e) {
    // Use the error code and stack trace captured at the throw site.
    e.Report();
  } catch (const std::exception& e) {
    WPILIB_ReportError(
        err::Error, "Unhandled exception in Watchdog callback: {}", e.what());
  } catch (...) {
    WPILIB_ReportError(
        err::Error,
        "Unhandled exception in Watchdog callback: unknown exception");
  }
}

class Watchdog::Impl {
 public:
  Impl();
  ~Impl();

  template <typename T>
  struct DerefGreater {
    constexpr bool operator()(const T& lhs, const T& rhs) const {
      return *lhs > *rhs;
    }
  };

  wpi::util::mutex m_mutex;
  std::atomic<HAL_NotifierHandle> m_notifier;
  wpi::util::priority_queue<Watchdog*, std::vector<Watchdog*>,
                            DerefGreater<Watchdog*>>
      m_watchdogs;

  // Track callback ownership independently of watchdog addresses, which can be
  // reused or moved while a callback is running. A weak reference also covers
  // capture destruction without keeping the captures alive.
  std::weak_ptr<std::function<void()>> m_runningCallback;
  std::condition_variable_any m_callbackDone;

  void Shutdown();

  // Only Main may acknowledge an alarm. A queue update can race with the
  // scheduler even before it takes the lock to dispatch the callback.
  void UpdateAlarm(bool ack = false);

  bool RunningOnCallbackThread() const {
    return std::this_thread::get_id() == m_thread.get_id();
  }

  bool IsCallbackRunning(const Watchdog& watchdog) const {
    const auto& callback = watchdog.m_callback;
    return callback && !m_runningCallback.owner_before(callback) &&
           !callback.owner_before(m_runningCallback);
  }

  void WaitForCallback(std::unique_lock<wpi::util::mutex>& lock,
                       const Watchdog& watchdog,
                       const Watchdog* other = nullptr) {
    if (!RunningOnCallbackThread()) {
      wpi::util::detail::WaitSignalLock waitLock{lock};
      m_callbackDone.wait(waitLock, [&] {
        return !IsCallbackRunning(watchdog) &&
               (!other || !IsCallbackRunning(*other));
      });
    }
  }

 private:
  void Main();

  std::thread m_thread;
};

Watchdog::Impl::Impl() {
  int32_t status = 0;
  m_notifier = HAL_CreateNotifier(&status);
  WPILIB_CheckErrorStatus(status, "starting watchdog notifier");
  HAL_SetNotifierName(m_notifier, "Watchdog", &status);

  m_thread = std::thread([=, this] { Main(); });
}

Watchdog::Impl::~Impl() {
  Shutdown();
}

void Watchdog::Impl::Shutdown() {
  // atomically set handle to 0, then clean
  HAL_NotifierHandle handle = m_notifier.exchange(0);
  HAL_DestroyNotifier(handle);

  // Join the thread to ensure the handler has exited.
  if (m_thread.joinable()) {
    m_thread.join();
  }
}

void Watchdog::Impl::UpdateAlarm(bool ack) {
  int32_t status = 0;
  // Return if we are being destructed, or were not created successfully
  auto notifier = m_notifier.load();
  if (notifier == 0) {
    return;
  }
  if (m_watchdogs.empty()) {
    HAL_CancelNotifierAlarm(notifier, ack, &status);
  } else {
    HAL_SetNotifierAlarm(notifier, m_watchdogs.top()->m_expirationTime.count(),
                         0, true, ack, &status);
  }
  WPILIB_CheckErrorStatus(status, "updating watchdog notifier alarm");
}

void Watchdog::Impl::Main() {
  for (;;) {
    HAL_NotifierHandle notifier = m_notifier.load();
    if (notifier == 0) {
      break;
    }
    if (WPI_WaitForObject(notifier) == 0) {
      break;
    }
    auto curTime = GetMonotonicTime();

    std::unique_lock lock(m_mutex);

    // The watchdog that triggered the alarm may have been removed or fed while
    // this thread was waiting for the mutex. Simulated time can also move
    // backward, so rearm the alarm.
    if (m_watchdogs.empty() || m_watchdogs.top()->m_expirationTime > curTime) {
      UpdateAlarm(true);
      continue;
    }

    auto watchdog = m_watchdogs.pop();
    watchdog->m_isExpired = true;

    // The callback can rearm, move, or destroy the watchdog.
    auto timeout = watchdog->m_timeout;
    bool reportTimeout = false;
    if (curTime - watchdog->m_lastTimeoutPrintTime > MIN_PRINT_PERIOD) {
      watchdog->m_lastTimeoutPrintTime = curTime;
      reportTimeout = !watchdog->m_suppressTimeoutMessage;
    }

    auto callback = watchdog->m_callback;
    m_runningCallback = callback;
    lock.unlock();
    std::exception_ptr failure;
    if (callback) {
      try {
        (*callback)();
      } catch (...) {
        failure = std::current_exception();
      }
      // Capture destructors can also access watchdogs.
      callback.reset();
    }
    lock.lock();
    m_runningCallback.reset();
    m_callbackDone.notify_all();

    // Release callback waiters before reporting either diagnostic.
    if (failure || reportTimeout) {
      lock.unlock();
      if (failure) {
        try {
          ReportCallbackFailure(failure);
        } catch (...) {
          // Still attempt to report the timeout.
        }
        // Exception destructors can also access watchdogs.
        failure = nullptr;
      }
      if (reportTimeout) {
        try {
          WPILIB_ReportWarning("Watchdog not fed within {:.6f}s",
                               timeout.value());
        } catch (...) {
          // A reporting failure must not stop the shared scheduler.
        }
      }
      lock.lock();
    }

    UpdateAlarm(true);
  }
}

Watchdog::Watchdog(wpi::units::second_t timeout, std::function<void()> callback)
    : m_timeout(timeout),
      m_callback(std::make_shared<std::function<void()>>(std::move(callback))) {
}

Watchdog::~Watchdog() {
  try {
    std::unique_lock lock(m_impl->m_mutex);
    m_impl->WaitForCallback(lock, *this);
    if (m_impl->m_watchdogs.remove(this)) {
      m_impl->UpdateAlarm();
    }
  } catch (const RuntimeError& e) {
    e.Report();
  }
}

Watchdog::Watchdog(Watchdog&& rhs) {
  *this = std::move(rhs);
}

Watchdog& Watchdog::operator=(Watchdog&& rhs) {
  if (this == &rhs) {
    return *this;
  }
  // Release the old callback after unlocking so captures can reenter Watchdog.
  decltype(m_callback) oldCallback;
  std::unique_lock lock(m_impl->m_mutex);
  m_impl->WaitForCallback(lock, *this, &rhs);
  if (m_impl->m_watchdogs.remove(this)) {
    m_impl->UpdateAlarm();
  }
  m_startTime = rhs.m_startTime;
  m_timeout = rhs.m_timeout;
  m_expirationTime = rhs.m_expirationTime;
  oldCallback = std::exchange(m_callback, std::move(rhs.m_callback));
  m_lastTimeoutPrintTime = rhs.m_lastTimeoutPrintTime;
  m_suppressTimeoutMessage = rhs.m_suppressTimeoutMessage;
  m_tracer = std::move(rhs.m_tracer);
  m_isExpired = rhs.m_isExpired;
  if (m_impl->m_watchdogs.remove(&rhs)) {
    m_impl->m_watchdogs.emplace(this);
  }
  return *this;
}

wpi::units::second_t Watchdog::GetTime() const {
  return GetMonotonicTime() - m_startTime;
}

void Watchdog::SetTimeout(wpi::units::second_t timeout) {
  m_startTime = GetMonotonicTime();
  m_tracer.ClearEpochs();

  std::scoped_lock lock(m_impl->m_mutex);
  m_timeout = timeout;
  m_isExpired = false;

  m_impl->m_watchdogs.remove(this);
  m_expirationTime = m_startTime + ToNanoseconds(m_timeout);
  m_impl->m_watchdogs.emplace(this);
  m_impl->UpdateAlarm();
}

wpi::units::second_t Watchdog::GetTimeout() const {
  std::scoped_lock lock(m_impl->m_mutex);
  return m_timeout;
}

bool Watchdog::IsExpired() const {
  std::scoped_lock lock(m_impl->m_mutex);
  return m_isExpired;
}

void Watchdog::AddEpoch(std::string_view epochName) {
  m_tracer.AddEpoch(epochName);
}

void Watchdog::PrintEpochs() {
  m_tracer.PrintEpochs();
}

void Watchdog::Reset() {
  Enable();
}

void Watchdog::Enable() {
  m_startTime = GetMonotonicTime();
  m_tracer.ClearEpochs();

  std::scoped_lock lock(m_impl->m_mutex);
  m_isExpired = false;

  m_impl->m_watchdogs.remove(this);
  m_expirationTime = m_startTime + ToNanoseconds(m_timeout);
  m_impl->m_watchdogs.emplace(this);
  m_impl->UpdateAlarm();
}

void Watchdog::Disable() {
  std::scoped_lock lock(m_impl->m_mutex);

  if (m_impl->m_watchdogs.remove(this)) {
    m_impl->UpdateAlarm();
  }
}

void Watchdog::SuppressTimeoutMessage(bool suppress) {
  std::scoped_lock lock(m_impl->m_mutex);
  m_suppressTimeoutMessage = suppress;
}

bool Watchdog::operator>(const Watchdog& rhs) const {
  return m_expirationTime > rhs.m_expirationTime;
}

Watchdog::Impl* Watchdog::GetImpl() {
  static Impl inst;
  return &inst;
}

void wpi::impl::ShutdownWatchdogs() {
  Watchdog::GetImpl()->Shutdown();
}
