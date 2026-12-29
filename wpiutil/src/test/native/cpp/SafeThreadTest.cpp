// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/SafeThread.hpp"

#include <atomic>
#include <memory>
#include <semaphore>
#include <utility>

#include <catch2/catch_test_macros.hpp>

#include "wpi/util/detail/WaitSignal.hpp"

namespace {

struct ExitState {
  std::binary_semaphore exiting{0};
  std::binary_semaphore finish{0};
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
        state->finish.acquire();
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
    // Join on this thread. On Windows the blocked TLS destructor holds the
    // loader lock, so another thread could not start until we release it.
    bool waited =
        wpi::util::detail::ObserveWait(state->finish, [&] { join(owner); });
    bool finished = state->finished;
    CHECK(expired);
    CHECK(waited);
    CHECK(finished);
  };

  SECTION("Explicit join") {
    checkJoin([](auto& owner) { owner->Join(); });
  }
  SECTION("Owner destruction") {
    checkJoin([](auto& owner) { owner.reset(); });
  }
}
