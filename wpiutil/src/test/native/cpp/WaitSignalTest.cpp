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

TEST_CASE("WaitSignalTest RestoresThreadJoiner", "[wpiutil]") {
  std::thread first{[] {}}, second{[] {}}, third{[] {}};
  int outerCalls = 0;
  int innerCalls = 0;
  wpi::util::detail::WithThreadJoiner(
      [&](std::thread& thread) {
        ++outerCalls;
        thread.join();
      },
      [&] {
        wpi::util::detail::WithThreadJoiner(
            [&](std::thread& thread) {
              ++innerCalls;
              thread.join();
            },
            [&] { wpi::util::detail::JoinThread(first); });
        wpi::util::detail::JoinThread(second);
      });
  wpi::util::detail::JoinThread(third);
  CHECK(outerCalls == 1);
  CHECK(innerCalls == 1);
  CHECK_FALSE(first.joinable());
  CHECK_FALSE(second.joinable());
  CHECK_FALSE(third.joinable());
}
