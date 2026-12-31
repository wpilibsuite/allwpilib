// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/cs/CvSink.hpp"

#include <algorithm>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <opencv2/imgcodecs/imgcodecs.hpp>

#include "wpi/cs/CvSource.hpp"

using namespace wpi::cs;
using wpi::util::PixelFormat;

TEST_CASE("CvSink preserves encoded MJPEG bytes when reusing a buffer",
          "[cscore][cv-sink]") {
  CvSource source{"source", PixelFormat::MJPEG, 64, 64, 30};
  CvSink sink{"sink", PixelFormat::UNKNOWN};
  sink.SetSource(source);
  cv::Mat pixels(64, 64, CV_8UC3);
  cv::RNG{42}.fill(pixels, cv::RNG::UNIFORM, 0, 256);
  std::vector<unsigned char> jpeg;
  auto checkFrame = [&] {
    cv::Mat encoded(jpeg);
    source.PutFrame(encoded, PixelFormat::MJPEG, false);
    cv::Mat image;
    REQUIRE(sink.GrabFrameDirectLastTime(image, -1) > 0);
    REQUIRE(image.type() == CV_8UC1);
    REQUIRE(image.cols == 1);
    REQUIRE(image.total() == jpeg.size());
    CHECK(std::equal(jpeg.begin(), jpeg.end(), image.data));
  };

  REQUIRE(cv::imencode(".jpg", pixels, jpeg));
  REQUIRE(jpeg.size() > pixels.total());
  checkFrame();
  pixels.setTo(cv::Scalar::all(0));
  REQUIRE(cv::imencode(".jpg", pixels, jpeg));
  REQUIRE(jpeg.size() < pixels.total());
  checkFrame();
}
