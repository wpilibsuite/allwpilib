// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

// clang-format off
#include "wpi/net/uv/AsyncFunction.hpp"
// clang-format on

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <semaphore>
#include <thread>
#include <type_traits>
#include <utility>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Prepare.hpp"

namespace wpi::net::uv {

TEST_CASE("UvAsyncFunctionTest Basic", "[uv][async-function]") {
  int prepare_cb_called = 0;
  int async_cb_called[2] = {0, 0};
  int close_cb_called = 0;
  std::atomic_bool fail{false};
  std::atomic_bool call0_check{false};
  std::atomic_bool call1_check{false};

  std::thread theThread;

  auto loop = Loop::Create();
  auto async = AsyncFunction<int(int)>::Create(loop);
  auto prepare = Prepare::Create(loop);

  loop->error.connect([&](Error) { fail = true; });

  prepare->error.connect([&](Error) { fail = true; });
  prepare->prepare.connect([&] {
    if (prepare_cb_called++) {
      return;
    }
    theThread = std::thread([&] {
      auto call0 = async->Call(0);
      auto call1 = async->Call(1);
      call0_check = call0.get() == 1;
      call1_check = call1.get() == 2;
    });
  });
  prepare->Start();

  async->error.connect([&](Error) { fail = true; });
  async->closed.connect([&] { close_cb_called++; });
  async->wakeup = [&](wpi::util::promise<int> out, int v) {
    ++async_cb_called[v];
    if (v == 1) {
      async->Close();
      prepare->Close();
    }
    out.set_value(v + 1);
  };

  loop->Run();

  if (fail) {
    FAIL();
  }

  REQUIRE(async_cb_called[0] == 1);
  REQUIRE(async_cb_called[1] == 1);
  REQUIRE(close_cb_called == 1);

  if (theThread.joinable()) {
    theThread.join();
  }
  REQUIRE(call0_check);
  REQUIRE(call1_check);
}

TEST_CASE("UvAsyncFunctionTest QueueDuringCallback", "[uv][async-function]") {
  const bool closeDuringCallback = GENERATE(false, true);
  CAPTURE(closeDuringCallback);
  auto loop = Loop::Create();
  auto async = AsyncFunction<int(int)>::Create(loop);
  std::promise<void> started;
  std::promise<void> queued;
  auto queuedFuture = queued.get_future();
  bool queuedDuringCallback = false;
  async->wakeup = [&](wpi::util::promise<int> out, int value) {
    if (value == 1) {
      started.set_value();
      queuedDuringCallback = queuedFuture.wait_for(std::chrono::seconds{30}) ==
                             std::future_status::ready;
    }
    if (closeDuringCallback || value == 2) {
      async->Close();
    }
    out.set_value(value);
  };

  auto first = async->Call(1);
  wpi::util::future<int> second;
  std::thread producer{[&] {
    started.get_future().wait();
    second = async->Call(2);
    queued.set_value();
  }};
  loop->Run();
  producer.join();

  CHECK(queuedDuringCallback);
  REQUIRE(first.is_ready());
  CHECK(first.get() == 1);
  REQUIRE(second.is_ready());
  CHECK(second.get() == (closeDuringCallback ? 0 : 2));
}

TEST_CASE("UvAsyncFunctionTest CloseThroughHandle", "[uv][async-function]") {
  auto loop = Loop::Create();
  auto async = AsyncFunction<void()>::Create(loop);
  bool called = false;
  async->wakeup = [&](wpi::util::promise<void>) { called = true; };
  async->closed.connect([&] { CHECK(async->Call().is_ready()); });

  auto pending = async->Call();
  loop->Walk([](Handle& handle) { handle.Close(); });
  CHECK(pending.is_ready());
  CHECK(async->Call().is_ready());
  loop->Run();

  CHECK_FALSE(called);
}

TEST_CASE("UvAsyncFunctionTest QueuedClose", "[uv][async-function]") {
  for (int i = 0; i < 1000; ++i) {
    auto loop = Loop::Create();
    auto async = AsyncFunction<int(int)>::Create(loop);
    async->wakeup = [&](wpi::util::promise<int> out, int value) {
      if (value == 1) {
        async->Close();
      }
      out.set_value(value);
    };

    std::thread thread{[&] { loop->Run(); }};
    // The first wakeup can process both calls. The second call must finish
    // signaling before its callback closes the handle.
    auto first = async->Call(0);
    auto second = async->Call(1);
    thread.join();

    CHECK(first.get() == 0);
    CHECK(second.get() == 1);
  }
}

TEST_CASE("UvAsyncFunctionTest Ref", "[uv][async-function]") {
  int prepare_cb_called = 0;
  int val = 0;
  std::atomic_bool call_check{false};

  std::thread theThread;

  auto loop = Loop::Create();
  auto async = AsyncFunction<int(int, int&)>::Create(loop);
  auto prepare = Prepare::Create(loop);

  prepare->prepare.connect([&] {
    if (prepare_cb_called++) {
      return;
    }
    theThread =
        std::thread([&] { call_check = async->Call(1, val).get() == 2; });
  });
  prepare->Start();

  async->wakeup = [&](wpi::util::promise<int> out, int v, int& r) {
    r = v;
    async->Close();
    prepare->Close();
    out.set_value(v + 1);
  };

  loop->Run();

  REQUIRE(val == 1);

  if (theThread.joinable()) {
    theThread.join();
  }
  REQUIRE(call_check);
}

TEST_CASE("UvAsyncFunctionTest Movable", "[uv][async-function]") {
  int prepare_cb_called = 0;
  std::atomic_bool val2_check{false};

  std::thread theThread;

  auto loop = Loop::Create();
  auto async =
      AsyncFunction<std::unique_ptr<int>(std::unique_ptr<int>)>::Create(loop);
  auto prepare = Prepare::Create(loop);

  prepare->prepare.connect([&] {
    if (prepare_cb_called++) {
      return;
    }
    theThread = std::thread([&] {
      auto val = std::make_unique<int>(1);
      auto val2 = async->Call(std::move(val)).get();
      val2_check = val2 != nullptr && *val2 == 1;
    });
  });
  prepare->Start();

  async->wakeup = [&](wpi::util::promise<std::unique_ptr<int>> out,
                      std::unique_ptr<int> v) {
    async->Close();
    prepare->Close();
    out.set_value(std::move(v));
  };

  loop->Run();

  if (theThread.joinable()) {
    theThread.join();
  }
  REQUIRE(val2_check);
}

TEST_CASE("UvAsyncFunctionTest CallIgnoreResult", "[uv][async-function]") {
  int prepare_cb_called = 0;

  std::thread theThread;

  auto loop = Loop::Create();
  auto async =
      AsyncFunction<std::unique_ptr<int>(std::unique_ptr<int>)>::Create(loop);
  auto prepare = Prepare::Create(loop);

  prepare->prepare.connect([&] {
    if (prepare_cb_called++) {
      return;
    }
    theThread = std::thread([&] { async->Call(std::make_unique<int>(1)); });
  });
  prepare->Start();

  async->wakeup = [&](wpi::util::promise<std::unique_ptr<int>> out,
                      std::unique_ptr<int> v) {
    async->Close();
    prepare->Close();
    out.set_value(std::move(v));
  };

  loop->Run();

  if (theThread.joinable()) {
    theThread.join();
  }
}

TEST_CASE("UvAsyncFunctionTest DiscardCompleted", "[uv][async-function]") {
  auto loop = Loop::Create();
  auto async = AsyncFunction<std::shared_ptr<int>()>::Create(loop);
  std::weak_ptr<int> value;
  async->wakeup = [&](wpi::util::promise<std::shared_ptr<int>> out) {
    auto owned = std::make_shared<int>(42);
    value = owned;
    out.set_value(std::move(owned));
    async->Close();
  };

  {
    auto result = async->Call();
    loop->Run();
    result.wait();
    REQUIRE_FALSE(value.expired());
  }
  // The async handle (and its promise factory) is still alive here.
  CHECK(value.expired());
}

TEST_CASE("UvAsyncFunctionTest VoidCall", "[uv][async-function]") {
  int prepare_cb_called = 0;

  std::thread theThread;

  auto loop = Loop::Create();
  auto async = AsyncFunction<void()>::Create(loop);
  auto prepare = Prepare::Create(loop);

  prepare->prepare.connect([&] {
    if (prepare_cb_called++) {
      return;
    }
    theThread = std::thread([&] { async->Call(); });
  });
  prepare->Start();

  async->wakeup = [&](wpi::util::promise<void> out) {
    async->Close();
    prepare->Close();
    out.set_value();
  };

  loop->Run();

  if (theThread.joinable()) {
    theThread.join();
  }
}

static void CheckQueuedTimeout(Loop& loop, const auto& pending) {
  // The call cannot complete until we run the loop. Keep the loop available
  // to unblock the worker even if wait_for() ignores its timeout.
  auto waiter = std::async(std::launch::async, [&] {
    return pending.wait_for(std::chrono::milliseconds{10});
  });
  auto status = waiter.wait_for(std::chrono::seconds{30});
  loop.Run();
  bool ready = waiter.get();
  CHECK(status == std::future_status::ready);
  CHECK_FALSE(ready);
  REQUIRE(pending.is_ready());
}

TEST_CASE("UvAsyncFunctionTest WaitFor", "[uv][async-function]") {
  auto loop = Loop::Create();
  auto async = AsyncFunction<int()>::Create(loop);
  async->wakeup = [&](wpi::util::promise<int> out) {
    async->Close();
    out.set_value(1);
  };

  auto pending = async->Call();
  CheckQueuedTimeout(*loop, pending);
  CHECK(pending.get() == 1);
}

TEST_CASE("UvAsyncFunctionTest VoidWaitFor", "[uv][async-function]") {
  auto loop = Loop::Create();
  auto async = AsyncFunction<void()>::Create(loop);
  async->wakeup = [&](wpi::util::promise<void> out) {
    async->Close();
    out.set_value();
  };

  auto pending = async->Call();
  CheckQueuedTimeout(*loop, pending);
}

TEMPLATE_TEST_CASE("UvAsyncFunctionTest WaitForDuringCallback",
                   "[uv][async-function]", int, void) {
  auto loop = Loop::Create();
  auto async = AsyncFunction<TestType()>::Create(loop);
  auto prepare = Prepare::Create(loop);
  std::binary_semaphore running{0}, entered{0}, finish{0};
  bool released = false;
  prepare->prepare.connect([&] {
    prepare->Close();
    running.release();
  });
  prepare->Start();
  async->wakeup = [&](wpi::util::promise<TestType> out) {
    async->Close();
    entered.release();
    released = finish.try_acquire_for(std::chrono::seconds{30});
    if constexpr (std::is_void_v<TestType>) {
      out.set_value();
    } else {
      out.set_value(1);
    }
  };

  std::thread runner{[&] { loop->Run(); }};
  running.acquire();
  bool ready;
  {
    auto pending = async->Call();
    entered.acquire();
    // Time out and discard the future while its callback is still running.
    ready = pending.wait_for(std::chrono::milliseconds{10});
  }
  finish.release();
  runner.join();
  CHECK_FALSE(ready);
  CHECK(released);
}

}  // namespace wpi::net::uv
