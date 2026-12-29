// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/SafeThread.hpp"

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
  std::binary_semaphore finished{0};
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
        state->finished.release();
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
    auto nativeHandle = owner->GetNativeThreadHandle();
    state->exiting.acquire();
    bool expired = !*owner;
    bool joined = false;
    bool joinable = false;
    bool sameThread = false;
    // Replace the join primitive itself. Detaching or skipping it cannot
    // release the TLS destructor, even if the caller is descheduled.
    wpi::util::detail::WithThreadJoiner(
        [&](std::thread& thread) {
          joinable = thread.joinable();
          sameThread = thread.native_handle() == nativeHandle;
          state->finish.release();
          thread.join();
          joined = true;
        },
        [&] { join(owner); });
    bool finished = state->finished.try_acquire();
    if (!joined) {
      state->finish.release();
      CHECK(state->finished.try_acquire_for(std::chrono::seconds{30}));
    }
    CHECK(expired);
    CHECK(joined);
    CHECK(joinable);
    CHECK(sameThread);
    CHECK(finished);
  };

  SECTION("Explicit join") {
    checkJoin([](auto& owner) { owner->Join(); });
  }
  SECTION("Owner destruction") {
    checkJoin([](auto& owner) { owner.reset(); });
  }
}
