// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Frame.hpp"

#include <limits>

#include <catch2/catch_test_macros.hpp>

#include "Notifier.hpp"
#include "RawSourceImpl.hpp"
#include "Telemetry.hpp"

using namespace wpi::cs;
using wpi::util::PixelFormat;

namespace {
struct FrameTest {
  wpi::util::Logger logger;
  Notifier notifier;
  Telemetry telemetry{notifier};
  RawSourceImpl source{"test", logger, notifier, telemetry, {}};
};
}  // namespace

TEST_CASE_METHOD(FrameTest, "Frame checks dimensions before allocation",
                 "[cscore][frame]") {
  CHECK(Image::IsValidSize(3840, 2160));
  CHECK(Image::IsValidSize(4096, 4096));
  CHECK_FALSE(Image::IsValidSize(4097, 4096));
  CHECK_FALSE(Image::IsValidSize(1, 8193));

  Frame frame{source, source.AllocImage(PixelFormat::BGR, 2, 2, 12), 1,
              WPI_TIMESRC_UNKNOWN};
  CHECK_FALSE(frame.GetImageMJPEG(65536, 65536, -1));
  CHECK_FALSE(frame.GetImageMJPEG(5000, 5000, -1));
  CHECK_FALSE(frame.GetImage(0, 1, PixelFormat::BGR));
  CHECK_FALSE(
      frame.GetImage(1, std::numeric_limits<int>::max(), PixelFormat::BGR));
  CHECK_FALSE(frame.GetExistingImage(1));
  auto image = frame.GetImage(4, 3, PixelFormat::BGRA);
  REQUIRE(image);
  CHECK(image->size() == 4 * 3 * 4);
}

TEST_CASE_METHOD(FrameTest, "Frame rejects invalid source storage",
                 "[cscore][frame]") {
  Frame frame{source, source.AllocImage(PixelFormat::BGR, 2, 2, 11), 1,
              WPI_TIMESRC_UNKNOWN};
  CHECK_FALSE(frame.GetImageMJPEG(3, 2, -1));
  CHECK_FALSE(frame.ConvertBGRToBGRA(frame.GetExistingImage()));
  CHECK_FALSE(frame.GetExistingImage(1));
}
