// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "Notifier.hpp"
#include "RawSinkImpl.hpp"
#include "RawSourceImpl.hpp"
#include "Telemetry.hpp"
#include "wpi/util/RawFrame.hpp"

using namespace wpi::cs;
using wpi::util::PixelFormat;

namespace {
class TestSource : public RawSourceImpl {
 public:
  using RawSourceImpl::RawSourceImpl;
  using SourceImpl::PutFrame;
};
}  // namespace

TEST_CASE("RawSink leaves the output unchanged on a zero timestamp",
          "[cscore][raw-sink]") {
  wpi::util::Logger logger;
  Notifier notifier;
  Telemetry telemetry{notifier};
  auto source = std::make_shared<TestSource>("source", logger, notifier,
                                             telemetry, VideoMode{});
  RawSinkImpl sink{"sink", logger, notifier, telemetry};
  sink.SetSource(source);
  wpi::util::RawFrame frame;

  SECTION("No allocation on the first grab") {
    source->PutFrame(PixelFormat::GRAY, 2, 2, "abcd", 0);
    CHECK(sink.GrabFrame(frame) == 0);
    CHECK(frame.data == nullptr);
    CHECK(frame.size == 0);
    CHECK(frame.width == 0);
  }

  SECTION("Timed grab preserves the previous frame") {
    source->PutFrame(PixelFormat::GRAY, 2, 2, "abcd", 1);
    REQUIRE(sink.GrabFrame(frame, 0.1, -1) == 1);
    source->PutFrame(PixelFormat::GRAY, 2, 2, "efgh", 0);
    CHECK(sink.GrabFrame(frame, 0.1, 1) == 0);
    CHECK(frame.timestamp == 1);
    REQUIRE(frame.data != nullptr);
    CHECK(frame.data[0] == 'a');
  }
}
