// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <opencv2/imgcodecs/imgcodecs.hpp>

#include "HttpCameraImpl.hpp"
#include "Notifier.hpp"
#include "Telemetry.hpp"
#include "wpi/cs/HttpCamera.hpp"
#include "wpi/cs/cscore_cpp.hpp"
#include "wpi/util/raw_istream.hpp"

namespace wpi::cs {

TEST_CASE("CameraSourceTest HTTPCamera", "[cscore][camera-source]") {
  auto source = HttpCamera("camera", "http://localhost:8000");
  wpi::cs::Shutdown();
}

class HttpCameraTest {
 public:
  bool Read(std::string data, size_t maxBytes) {
    wpi::util::raw_mem_istream is{data};
    bool ok = camera.DeviceStreamFrame(is, buf, maxBytes);
    remaining = is.in_avail();
    return ok;
  }

  wpi::util::Logger logger;
  Notifier notifier;
  Telemetry telemetry{notifier};
  HttpCameraImpl camera{"camera", CS_HTTP_UNKNOWN, logger, notifier, telemetry};
  std::string buf;
  size_t remaining = 0;
};

TEST_CASE_METHOD(HttpCameraTest,
                 "HTTP camera rejects invalid lengths before reading",
                 "[cscore][http-camera]") {
  for (auto length :
       {"0", "-1", "12x", "1025", "4294967295", "18446744073709551616"}) {
    CHECK_FALSE(
        Read(std::string{"Content-Length: "} + length + "\r\n\r\nbody", 1024));
    CHECK(remaining == 4);
    CHECK_FALSE(camera.GetCurFrame());
  }
  CHECK_FALSE(Read("Content-Length: \r\n\r\nbody", 1024));
  CHECK_FALSE(Read("Content-Length: 1\r\nContent-Length: 2\r\n\r\nbody", 1024));
}

TEST_CASE_METHOD(HttpCameraTest, "HTTP camera bounds both multipart paths",
                 "[cscore][http-camera]") {
  std::vector<unsigned char> jpeg;
  REQUIRE(cv::imencode(".jpg", cv::Mat::zeros(4, 8, CV_8UC3), jpeg));
  std::string body(jpeg.begin(), jpeg.end());
  std::string header =
      "Content-Length: " + std::to_string(body.size()) + "\r\n";
  CHECK_FALSE(Read(header + "\r\n" + body, body.size() - 1));
  CHECK(remaining == body.size());
  CHECK(Read(header + "\r\n" + body, body.size()));
  CHECK_FALSE(Read("\r\n" + body, body.size() - 1));
  CHECK(buf.size() < body.size());
  CHECK(remaining == 1);
  CHECK_FALSE(Read("\r\n" + body, 8));
  CHECK(buf.size() <= 8);
  CHECK(Read("\r\n" + body, body.size()));
  CHECK(buf == body);
  CHECK(camera.GetCurFrame().GetOriginalWidth() == 8);
}

}  // namespace wpi::cs
