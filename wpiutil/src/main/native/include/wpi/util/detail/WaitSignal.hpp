// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <semaphore>
#include <thread>

#include "wpi/util/function_ref.hpp"

namespace wpi::util::detail {

/**
 * Runs an operation with a one-shot signal for synchronization tests.
 * Only the calling thread can trigger the signal. If the operation skips
 * the wait, release the peer on return so the test can report the failure.
 *
 * @param signal Semaphore to release exactly once.
 * @param operation Operation expected to unlock a WaitSignalLock while waiting.
 * @return True if the operation reached the wait.
 */
[[nodiscard]]
bool ObserveWait(std::binary_semaphore& signal, function_ref<void()> operation);

/** Signals the current observer when a condition variable releases its lock. */
void SignalWait();

/**
 * Forwards a condition variable's lock operations and signals its first unlock.
 * The signal comes from the wait itself when it releases the lock.
 *
 * @tparam Lock Lock type accepted by std::condition_variable_any.
 */
template <typename Lock>
class WaitSignalLock {
 public:
  /**
   * Wraps an already held lock.
   *
   * @param lock Lock to forward operations to.
   */
  explicit WaitSignalLock(Lock& lock) : m_lock{lock} {}

  /** Reacquires the underlying lock. */
  void lock() { m_lock.lock(); }

  /** Releases the underlying lock and signals the current observer. */
  void unlock() {
    m_lock.unlock();
    SignalWait();
  }

 private:
  Lock& m_lock;
};

/**
 * Runs an operation with a replacement for the native thread join primitive.
 * The replacement runs on the calling thread and must join or detach the
 * thread.
 *
 * @param joiner Replacement join primitive for the duration of the operation.
 * @param operation Operation expected to call JoinThread().
 */
void WithThreadJoiner(function_ref<void(std::thread&)> joiner,
                      function_ref<void()> operation);

/**
 * Joins a thread using the current test joiner, if one is installed.
 *
 * @param thread Native thread to join.
 */
void JoinThread(std::thread& thread);

}  // namespace wpi::util::detail
