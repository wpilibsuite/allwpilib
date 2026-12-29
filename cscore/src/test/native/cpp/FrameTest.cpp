// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Frame.hpp"

#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <opencv2/imgcodecs/imgcodecs.hpp>

#include "JpegUtil.hpp"
#include "Notifier.hpp"
#include "RawSourceImpl.hpp"
#include "Telemetry.hpp"
#include "wpi/util/raw_istream.hpp"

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

TEST_CASE_METHOD(FrameTest, "Encoded MJPEG frames use JPEG pixel dimensions",
                 "[cscore][frame]") {
  cv::Mat pixels(240, 320, CV_8UC3);
  cv::RNG{42}.fill(pixels, cv::RNG::UNIFORM, 0, 256);
  std::vector<unsigned char> jpeg;
  REQUIRE(cv::imencode(".jpg", pixels, jpeg));
  REQUIRE(jpeg.size() > Image::MAX_DIMENSION);

  // CvSource passes the dimensions of the encoded byte matrix.
  WPI_RawFrame input{};
  input.pixelFormat = WPI_PIXFMT_MJPEG;
  input.data = jpeg.data();
  input.size = jpeg.size();
  input.width = 1;
  input.height = static_cast<int>(jpeg.size());
  source.PutFrame(input);
  auto frame = source.GetCurFrame();
  REQUIRE(frame);
  CHECK(frame.GetOriginalWidth() == pixels.cols);
  CHECK(frame.GetOriginalHeight() == pixels.rows);
  auto image = frame.GetImageMJPEG(pixels.cols, pixels.rows, -1);
  REQUIRE(image);
  CHECK(image == frame.GetExistingImage());
  CHECK(image->vec() == jpeg);
  CHECK(frame.GetImage(pixels.cols, pixels.rows, PixelFormat::BGR));

  --input.size;  // missing end of image
  source.PutFrame(input);
  CHECK_FALSE(source.GetCurFrame());
}

TEST_CASE_METHOD(FrameTest, "JPEG readers validate the frame and scan headers",
                 "[cscore][frame]") {
  auto check = [](std::string data) {
    int width, height;
    CHECK_FALSE(GetJpegSize(data, &width, &height));
    wpi::util::raw_mem_istream is{data};
    std::string buf;
    CHECK_FALSE(ReadJpeg(is, buf, &width, &height, data.size()));
  };
  using namespace std::literals;
  auto header = "\xff\xd8\xff\xc0\x00\x0b\x08\x00\x01\x00\x01\x01\x01\x11\x00"s;
  auto scan = "\xff\xda\x00\x08\x01\x01\x00\x00\x3f\x00\x01\xff\xd9"s;
  check("\xff\xd8\xff\xd9");
  check("\xff\xd8" + scan);
  check(header + "\xff\xd9");
  check(header + scan.substr(0, scan.size() - 1));
  check(header + header.substr(2) + scan);
  for (auto pos : {5, 8, 10, 11}) {
    auto invalid = header;
    invalid[pos] = 0;
    check(invalid + scan);
  }
  header[9] = 0x40;
  check(header + scan);
}

TEST_CASE_METHOD(FrameTest, "JPEG decode only caches verified output",
                 "[cscore][frame]") {
  auto jpeg = source.AllocImage(PixelFormat::MJPEG, 8, 4, 0);
  REQUIRE(cv::imencode(".jpg", cv::Mat::zeros(4, 8, CV_8UC3), jpeg->vec()));
  std::string data{jpeg->str()};
  data += "next";
  wpi::util::raw_mem_istream is{data};
  std::string buf;
  int width, height;
  REQUIRE(ReadJpeg(is, buf, &width, &height, data.size()));
  CHECK(width == 8);
  CHECK(height == 4);
  CHECK(buf == jpeg->str());
  CHECK(is.in_avail() == 4);

  Frame frame{source, std::move(jpeg), 1, WPI_TIMESRC_UNKNOWN};
  auto image = frame.GetExistingImage();
  image->width = 7;
  CHECK_FALSE(frame.GetImage(2, 2, PixelFormat::GRAY));
  CHECK_FALSE(frame.Convert(image, PixelFormat::BGRA));
  CHECK_FALSE(frame.GetExistingImage(1));
  image->width = 8;
  REQUIRE(frame.ConvertMJPEGToGray(image));
  REQUIRE(frame.ConvertMJPEGToBGR(image));
  CHECK(frame.GetImage(2, 2, PixelFormat::BGR));
}

TEST_CASE_METHOD(FrameTest, "Undecodable JPEG is a bad frame",
                 "[cscore][frame]") {
  // Structurally complete, but missing the quantization table.
  auto jpeg = source.AllocImage(PixelFormat::MJPEG, 1, 1, 0);
  jpeg->vec() = {0xff, 0xd8, 0xff, 0xc0, 0, 11, 8, 0, 1, 0,  1, 1, 1,    0x11,
                 0,    0xff, 0xda, 0,    8, 1,  1, 0, 0, 63, 0, 1, 0xff, 0xd9};
  Frame frame{source, std::move(jpeg), 1, WPI_TIMESRC_UNKNOWN};
  CHECK_FALSE(frame.GetImage(2, 2, PixelFormat::GRAY));
  CHECK_FALSE(frame.GetImageMJPEG(2, 2, -1));
  CHECK_FALSE(frame.GetExistingImage(1));
}
