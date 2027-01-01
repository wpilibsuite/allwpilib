// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>

#include "wpi/system/Tracer.hpp"
#include "wpi/units/time.hpp"

namespace wpi {

namespace impl {
// Permanently stops all watchdogs, first waiting for any running callback to
// finish. Used by RobotPy when the program is exiting.
void ShutdownWatchdogs();
}  // namespace impl

/**
 * A class that's a wrapper around a watchdog timer.
 *
 * When the timer expires, the user-provided callback runs before the timeout
 * warning is reported to the Driver Station. Callback exceptions are reported
 * separately and do not prevent other watchdogs from running.
 *
 * The watchdog is initialized disabled, so the user needs to call Enable()
 * before use.
 */
class Watchdog {
 public:
  /**
   * Watchdog constructor.
   *
   * @param timeout  The watchdog's timeout in seconds with nanosecond
   *                 resolution.
   * @param callback This function is called when the timeout expires.
   */
  Watchdog(wpi::units::second_t timeout, std::function<void()> callback);

  template <typename Callable, typename Arg, typename... Args>
  Watchdog(wpi::units::second_t timeout, Callable&& f, Arg&& arg,
           Args&&... args)
      : Watchdog(timeout,
                 std::bind(std::forward<Callable>(f), std::forward<Arg>(arg),
                           std::forward<Args>(args)...)) {}

  /**
   * Disables the watchdog. If the callback is running on another thread, this
   * waits for it to finish, so resources the callback uses can be safely
   * destroyed afterward.
   */
  ~Watchdog();

  /**
   * If the callback for the rhs is running on another thread, this blocks until
   * it finishes to prevent use-after-free.
   */
  Watchdog(Watchdog&& rhs);
  /**
   * If the callback for either the lhs or rhs is running on another thread,
   * this blocks until it finishes to prevent use-after-free.
   */
  Watchdog& operator=(Watchdog&& rhs);

  /**
   * Returns the time since the watchdog was last fed.
   */
  wpi::units::second_t GetTime() const;

  /**
   * Sets the watchdog's timeout.
   *
   * @param timeout The watchdog's timeout in seconds with nanosecond
   *                resolution.
   */
  void SetTimeout(wpi::units::second_t timeout);

  /**
   * Returns the watchdog's timeout.
   */
  wpi::units::second_t GetTimeout() const;

  /**
   * Returns true if the watchdog timer has expired.
   */
  bool IsExpired() const;

  /**
   * Adds time since last epoch to the list printed by PrintEpochs().
   *
   * Epochs are a way to partition the time elapsed so that when overruns occur,
   * one can determine which parts of an operation consumed the most time.
   *
   * @param epochName The name to associate with the epoch.
   */
  void AddEpoch(std::string_view epochName);

  /**
   * Queues the current epochs for background reporting to the Driver Station.
   */
  void PrintEpochs();

  /**
   * Resets the watchdog timer.
   *
   * This also enables the timer if it was previously disabled.
   */
  void Reset();

  /**
   * Enables the watchdog timer.
   */
  void Enable();

  /**
   * Disables the watchdog timer.
   */
  void Disable();

  /**
   * Enable or disable suppression of the generic timeout message.
   *
   * This may be desirable if the user-provided callback already prints a more
   * specific message.
   *
   * @param suppress Whether to suppress generic timeout message.
   */
  void SuppressTimeoutMessage(bool suppress);

 private:
  friend void impl::ShutdownWatchdogs();

  // Used for timeout print rate-limiting
  static constexpr std::chrono::nanoseconds MIN_PRINT_PERIOD =
      std::chrono::seconds{1};

  // Monotonic times from the HAL clock. Seconds in a double can't hold
  // nanosecond-resolution timestamps once the clock is large.
  std::chrono::nanoseconds m_startTime{0};
  wpi::units::second_t m_timeout;
  std::chrono::nanoseconds m_expirationTime{0};
  std::shared_ptr<std::function<void()>> m_callback;
  std::chrono::nanoseconds m_lastTimeoutPrintTime{0};

  Tracer m_tracer;
  bool m_isExpired = false;

  bool m_suppressTimeoutMessage = false;

  class Impl;
  Impl* const m_impl = GetImpl();

  bool operator>(const Watchdog& rhs) const;

  static Impl* GetImpl();
};

}  // namespace wpi
