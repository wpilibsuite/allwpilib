// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/CallbackManager.hpp"

#include <chrono>
#include <climits>
#include <functional>
#include <memory>
#include <semaphore>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace std::chrono_literals;

namespace {

class TestThread : public wpi::util::CallbackThread<TestThread, int> {
 public:
  using CallbackThread::CallbackThread;

  bool Matches(const ListenerData&, int) { return true; }
  void SetListener(int*, unsigned int) {}
  void DoCallback(const std::function<void(const int&)>& callback, int data) {
    callback(data);
  }
};

class TestManager : public wpi::util::CallbackManager<TestManager, TestThread> {
 public:
  using CallbackManager::DoAdd;
  using CallbackManager::Send;

  void Start() { DoStart(); }
};

}  // namespace

TEST_CASE("CallbackManagerTest RemoveDuringCallback", "[wpiutil]") {
  std::binary_semaphore started{0};
  std::binary_semaphore resume{0};
  auto state = std::make_shared<int>(0);
  std::weak_ptr<int> lifetime = state;
  TestManager manager;
  auto uid = manager.DoAdd([state = std::move(state), &started, &resume](int) {
    auto* gate = &resume;
    started.release();
    gate->acquire();
  });

  SECTION("Directed") {
    manager.Send(uid, 1);
  }
  SECTION("Broadcast") {
    manager.Send(UINT_MAX, 1);
  }

  bool running = started.try_acquire_for(2s);
  auto owners = lifetime.use_count();
  manager.Remove(uid);
  bool aliveDuringCallback = !lifetime.expired();
  resume.release();

  REQUIRE(running);
  REQUIRE(manager.WaitForQueue(2.0));
  CHECK(owners == 1);
  CHECK(aliveDuringCallback);
  CHECK(lifetime.expired());
}

TEST_CASE("CallbackManagerTest CallbackCleanupAllowsReentry", "[wpiutil]") {
  struct Listener {
    TestManager& manager;
    unsigned int uid;
    ~Listener() { manager.Remove(uid); }
  };

  int calls = 0;
  TestManager manager;
  auto other = manager.DoAdd([&](int) { ++calls; });
  unsigned int uid =
      manager.DoAdd([&, listener = std::make_shared<Listener>(manager, other)](
                        int) { manager.Remove(uid); });

  SECTION("Direct removal") {
    manager.Remove(uid);
  }
  SECTION("Self removal") {
    manager.Send(uid, 1);
  }

  manager.Send(UINT_MAX, 2);
  REQUIRE(manager.WaitForQueue(2.0));
  CHECK(calls == 0);
}

TEST_CASE("CallbackManagerTest PolledAndCallbackListeners", "[wpiutil]") {
  std::vector<int> received;
  TestManager manager;
  auto poller = manager.CreatePoller();
  auto polled = manager.DoAdd(poller);
  manager.DoAdd(std::function<void(const int&)>{});
  manager.DoAdd([&](int data) { received.push_back(data); });

  manager.Send(polled, 1);
  manager.Send(UINT_MAX, 2);
  REQUIRE(manager.WaitForQueue(2.0));
  bool timedOut = false;
  CHECK(manager.Poll(poller, 0, &timedOut) == std::vector<int>{1, 2});

  manager.RemovePoller(poller);
  // UINT_MAX denotes a listener without a poller.
  manager.RemovePoller(UINT_MAX);
  manager.Send(UINT_MAX, 3);
  REQUIRE(manager.WaitForQueue(2.0));
  CHECK(received == std::vector<int>{2, 3});
}
