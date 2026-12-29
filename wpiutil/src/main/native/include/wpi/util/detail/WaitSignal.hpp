// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <semaphore>

#include "wpi/util/function_ref.hpp"

namespace wpi::util::detail {

/**
 * Runs an operation with a one-shot signal for synchronization tests.
 * The observer is local to the calling thread. If the operation skips the
 * wait, release the peer on return so the test can report the failure.
 *
 * @param signal Semaphore to release exactly once.
 * @param operation Operation expected to signal a wait or hand off the signal.
 * @return True if the operation signaled the wait or handed off the signal.
 */
[[nodiscard]]
bool ObserveWait(std::binary_semaphore& signal, function_ref<void()> operation);

/**
 * Transfers the current one-shot signal to a worker about to wait.
 * The observer must keep the semaphore alive until the worker finishes.
 *
 * @return Semaphore for the worker to release, or nullptr if unobserved.
 */
[[nodiscard]]
std::binary_semaphore* TakeWaitSignal();

/** Releases the current observer's one-shot signal, if any. */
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
 * Signals the current observer at join entry and joins the thread.
 *
 * @tparam Thread Thread type providing join().
 * @param thread Thread to join.
 */
template <typename Thread>
void JoinThread(Thread& thread) {
  SignalWait();
  thread.join();
}

}  // namespace wpi::util::detail
