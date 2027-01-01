// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/SafeThread.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <semaphore>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "wpi/util/detail/WaitSignal.hpp"

namespace {

struct ExitState {
  std::binary_semaphore exiting{0};
  std::binary_semaphore finish{0};
  std::atomic<bool> timedOut{false};
  std::atomic<bool> finished{false};
};

class ExitingThread : public wpi::util::SafeThread {
 public:
  explicit ExitingThread(std::shared_ptr<ExitState> state)
      : m_state{std::move(state)} {}

  void Main() override {
    struct OnExit {
      std::shared_ptr<ExitState> state;

      ~OnExit() {
        state->exiting.release();
        // A join that skips SignalWait() must still be able to return.
        state->timedOut =
            !state->finish.try_acquire_for(std::chrono::seconds{30});
        state->finished = true;
      }
    };
    // Thread-local destruction runs after the SafeThread object is destroyed.
    thread_local OnExit onExit{m_state};
  }

 private:
  std::shared_ptr<ExitState> m_state;
};

}  // namespace

TEST_CASE("SafeThreadTest JoinAfterThreadObjectDestruction", "[wpiutil]") {
  auto state = std::make_shared<ExitState>();
  auto checkJoin = [&](auto join) {
    auto owner = std::make_unique<wpi::util::SafeThreadOwner<ExitingThread>>();
    owner->Start(state);
    state->exiting.acquire();
    bool expired = !*owner;
    // Release the blocked TLS destructor at join entry. On Windows it holds
    // the loader lock, so we cannot start a helper thread at this point.
    bool joining =
        wpi::util::detail::ObserveWait(state->finish, [&] { join(owner); });
    // The actual join must synchronize with the end of TLS destruction.
    bool finished = state->finished;
    CHECK(expired);
    CHECK(joining);
    CHECK_FALSE(state->timedOut.load());
    CHECK(finished);
  };

  SECTION("Explicit join") {
    checkJoin([](auto& owner) { owner->Join(); });
  }
  SECTION("Owner destruction") {
    checkJoin([](auto& owner) { owner.reset(); });
  }
}
