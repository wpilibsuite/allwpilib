// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

/* Copyright Joyent, Inc. and other Node contributors. All rights reserved.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to
 * deal in the Software without restriction, including without limitation the
 * rights to use, copy, modify, merge, publish, distribute, sublicense, and/or
 * sell copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS
 * IN THE SOFTWARE.
 */

// clang-format off
#include "wpi/net/uv/Loop.hpp"
// clang-format on

#include <catch2/catch_test_macros.hpp>

#include "wpi/net/uv/Poll.hpp"
#include "wpi/net/uv/Timer.hpp"

namespace wpi::net::uv {

TEST_CASE("UvLoopTest FailedPollInitialization", "[uv][loop]") {
  auto loop = Loop::Create();
  int errors = 0;
  loop->error.connect([&](Error) { ++errors; });
  for (int i = 0; i < 1000; ++i) {
    CHECK(Poll::Create(loop, -1) == nullptr);
    CHECK(Poll::CreateSocket(loop, static_cast<uv_os_sock_t>(-1)) == nullptr);
  }
  CHECK(errors == 2000);
  loop->Run();
  int handles = 0;
  loop->Walk([&](Handle&) { ++handles; });
  CHECK(handles == 0);
}

TEST_CASE("UvLoopTest Walk", "[uv][loop]") {
  int seen_timer_handle = 0;

  auto loop = Loop::Create();
  auto timer = Timer::Create(loop);

  loop->error.connect([](Error) { FAIL(); });

  timer->error.connect([](Error) { FAIL(); });

  timer->timeout.connect([&, theTimer = timer.get()] {
    theTimer->GetLoopRef().Walk([&](Handle& it) {
      if (&it == timer.get()) {
        seen_timer_handle++;
      }
    });
    theTimer->Close();
  });
  timer->Start(Timer::Time{1});

  // Start event loop, expect to see the timer handle
  REQUIRE(seen_timer_handle == 0);
  loop->Run();
  REQUIRE(seen_timer_handle == 1);

  // Loop is finished, should not see our timer handle
  seen_timer_handle = 0;
  loop->Walk([&](Handle& it) {
    if (&it == timer.get()) {
      seen_timer_handle++;
    }
  });
  REQUIRE(seen_timer_handle == 0);
}

}  // namespace wpi::net::uv
