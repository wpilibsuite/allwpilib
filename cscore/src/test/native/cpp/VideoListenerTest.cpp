// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/cs/VideoListener.hpp"

#include <chrono>
#include <future>
#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "wpi/cs/RawSource.hpp"

using namespace std::chrono_literals;

namespace wpi::cs {

TEST_CASE("VideoListenerTest MutableCallbackState",
          "[cscore][video-listener]") {
  auto result = std::make_shared<std::promise<int>>();
  auto future = result->get_future();
  VideoListener listener{
      [result, count = 0](const VideoEvent& event) mutable {
        if (event.name != "listener-test") {
          return;
        }
        ++count;
        if (event.kind == VideoEvent::SOURCE_DESTROYED) {
          result->set_value(count);
        }
      },
      VideoEvent::SOURCE_CREATED | VideoEvent::SOURCE_DESTROYED, false};

  {
    RawSource source{"listener-test", wpi::util::PixelFormat::BGR, 640, 480,
                     30};
  }

  REQUIRE(future.wait_for(2s) == std::future_status::ready);
  CHECK(future.get() == 2);
}

}  // namespace wpi::cs
