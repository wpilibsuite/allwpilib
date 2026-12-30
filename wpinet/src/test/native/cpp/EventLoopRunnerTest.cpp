// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/EventLoopRunner.hpp"

#include <chrono>
#include <future>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/net/uv/Timer.hpp"

namespace wpi::net {

TEST_CASE("EventLoopRunner allows GetLoop during inline dispatch",
          "[eventloop]") {
  using namespace std::chrono_literals;
  const bool synchronous = GENERATE(false, true);
  CAPTURE(synchronous);

  std::promise<uv::Loop*> callbackStarted;
  auto started = callbackStarted.get_future();
  std::promise<void> lookupDone;
  bool gotLoopDuringCallback = false;
  auto callback = [&](uv::Loop& loop) {
    callbackStarted.set_value(&loop);
    // Bound the wait so a held thread lock causes a failure instead of a hang.
    gotLoopDuringCallback =
        lookupDone.get_future().wait_for(3s) == std::future_status::ready;
  };

  EventLoopRunner runner;
  runner.ExecSync([&](uv::Loop& loop) {
    // Dispatch from the loop thread so AsyncFunction calls the callback inline.
    uv::Timer::SingleShot(loop, 0ms, [&] {
      if (synchronous) {
        runner.ExecSync(callback);
      } else {
        runner.ExecAsync(callback);
      }
    });
  });

  REQUIRE(started.wait_for(3s) == std::future_status::ready);
  auto loop = runner.GetLoop();
  lookupDone.set_value();
  runner.Stop();

  CHECK(gotLoopDuringCallback);
  CHECK(loop.get() == started.get());
}

}  // namespace wpi::net
