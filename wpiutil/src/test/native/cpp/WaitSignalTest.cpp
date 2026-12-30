// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/detail/WaitSignal.hpp"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <semaphore>
#include <thread>

#include <catch2/catch_test_macros.hpp>

TEST_CASE("WaitSignalTest ObservesUnlock", "[wpiutil]") {
  std::mutex mutex;
  std::condition_variable_any changed;
  std::binary_semaphore signal{0};
  bool ready = false;
  bool signaled = false;
  std::thread peer{[&] {
    signaled = signal.try_acquire_for(std::chrono::seconds{30});
    {
      std::scoped_lock lock{mutex};
      ready = true;
    }
    changed.notify_all();
  }};
  bool waited = wpi::util::detail::ObserveWait(signal, [&] {
    std::unique_lock lock{mutex};
    wpi::util::detail::WaitSignalLock waitLock{lock};
    changed.wait(waitLock, [&] { return ready; });
  });
  peer.join();
  CHECK(signaled);
  CHECK(waited);
}

TEST_CASE("WaitSignalTest RejectsSatisfiedPredicate", "[wpiutil]") {
  std::mutex mutex;
  std::condition_variable_any changed;
  std::binary_semaphore signal{0};
  bool waited = wpi::util::detail::ObserveWait(signal, [&] {
    std::unique_lock lock{mutex};
    wpi::util::detail::WaitSignalLock waitLock{lock};
    changed.wait(waitLock, [] { return true; });
  });
  CHECK_FALSE(waited);
  // Skipping the wait must still release a peer for failure cleanup.
  CHECK(signal.try_acquire());
}

TEST_CASE("WaitSignalTest SignalsAndJoins", "[wpiutil]") {
  // A detached thread can finish before its caller runs again. Check the
  // operation itself as well as the real thread's lifetime in SafeThreadTest.
  struct RecordingThread {
    std::binary_semaphore signal{0};
    bool joined = false;
    bool signaled = false;

    void join() {
      joined = true;
      signaled = signal.try_acquire_for(std::chrono::seconds{30});
    }

    void detach() {}
  } thread;

  bool observed = wpi::util::detail::ObserveWait(
      thread.signal, [&] { wpi::util::detail::JoinThread(thread); });
  CHECK(observed);
  CHECK(thread.joined);
  CHECK(thread.signaled);
}
