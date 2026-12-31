// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <stdint.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "MjpegServerImpl.hpp"
#include "Notifier.hpp"
#include "RawSourceImpl.hpp"
#include "Telemetry.hpp"
#include "wpi/net/NetworkAcceptor.hpp"
#include "wpi/net/NetworkStream.hpp"

using namespace std::chrono_literals;
using namespace wpi::cs;

namespace {

struct Result {
  bool accepted = false;
  bool attemptedWrite = false;
  std::string response;
};

struct ClientState {
  std::atomic_bool receivedFrame{false};
  std::atomic_bool disconnected{false};
};

class TestStream : public wpi::net::NetworkStream {
 public:
  TestStream(std::string request, bool stalled,
             std::shared_ptr<ClientState> client)
      : m_request{std::move(request)},
        m_stalled{stalled},
        m_client{std::move(client)} {}

  std::future<Result> GetResult() { return m_closed.get_future(); }

  size_t receive(char* data, size_t len, Error* err, int) override {
    if (m_request.empty()) {
      *err = Error::WOULD_BLOCK;
      return 0;
    }
    size_t count = m_request.copy(data, std::min(len, size_t{7}));
    m_request.erase(0, count);
    return count;
  }

  size_t send(const char* data, size_t len, Error* err) override {
    m_result.attemptedWrite = true;
    if (m_client && m_client->disconnected) {
      *err = Error::CONNECTION_CLOSED;
      return 0;
    }
    if (m_stalled) {
      *err = Error::WOULD_BLOCK;
      return 0;
    }
    size_t count = std::min(len, size_t{32});
    m_result.response.append(data, count);
    if (m_client && m_result.response.ends_with("\xff\xd9")) {
      m_client->receivedFrame = true;
    }
    return count;
  }

  void close() override { m_closed.set_value(std::move(m_result)); }
  std::string_view getPeerIP() const override { return "127.0.0.1"; }
  int getPeerPort() const override { return 0; }
  void setNoDelay() override {}
  bool setBlocking(bool enabled) override {
    m_result.accepted = !enabled;
    return !enabled;
  }
  int getNativeHandle() const override { return -1; }

 private:
  std::string m_request;
  bool m_stalled;
  std::shared_ptr<ClientState> m_client;
  Result m_result;
  std::promise<Result> m_closed;
};

class TestAcceptor : public wpi::net::NetworkAcceptor {
 public:
  int start() override { return 0; }
  void shutdown() override {
    std::scoped_lock lock{m_mutex};
    m_done = true;
    m_cv.notify_one();
  }

  std::unique_ptr<wpi::net::NetworkStream> accept() override {
    std::unique_lock lock{m_mutex};
    m_cv.wait(lock, [&] { return m_done || !m_pending.empty(); });
    if (m_done) {
      return nullptr;
    }
    auto stream = std::move(m_pending.front());
    m_pending.pop_front();
    return stream;
  }

  std::future<Result> Connect(std::string request, bool stalled = false,
                              std::shared_ptr<ClientState> client = nullptr) {
    std::scoped_lock lock{m_mutex};
    auto stream = std::make_unique<TestStream>(std::move(request), stalled,
                                               std::move(client));
    auto result = stream->GetResult();
    m_pending.emplace_back(std::move(stream));
    m_cv.notify_one();
    return result;
  }

 private:
  std::mutex m_mutex;
  std::condition_variable m_cv;
  bool m_done = false;
  std::deque<std::unique_ptr<TestStream>> m_pending;
};

struct ServerTest {
  wpi::util::Logger logger;
  Notifier notifier;
  Telemetry telemetry{notifier};
  std::unique_ptr<TestAcceptor> acceptor = std::make_unique<TestAcceptor>();
  TestAcceptor& clients = *acceptor;
  MjpegServerImpl server{
      "test", logger, notifier, telemetry, "", 0, std::move(acceptor), 1s};

  Result Request(std::string request, bool stalled = false) {
    auto result = clients.Connect(std::move(request), stalled);
    REQUIRE(result.wait_for(5s) == std::future_status::ready);
    return result.get();
  }
};
}  // namespace

TEST_CASE_METHOD(ServerTest,
                 "MJPEG bounds incomplete connections and reuses workers",
                 "[cscore][mjpeg-server]") {
  std::vector<std::future<Result>> pending;
  for (int i = 0; i < 12; ++i) {
    pending.emplace_back(clients.Connect("GET / HTTP/1.0\r\n"));
  }
  auto rejected = Request("GET / HTTP/1.0\r\n\r\n");
  CHECK_FALSE(rejected.accepted);
  for (auto& result : pending) {
    REQUIRE(result.wait_for(5s) == std::future_status::ready);
    auto client = result.get();
    CHECK(client.accepted);
    CHECK_FALSE(client.attemptedWrite);
  }
  auto next = Request("GET / HTTP/1.0\r\n\r\n");
  CHECK(next.response.starts_with("HTTP/1.0 200"));
}

TEST_CASE_METHOD(ServerTest,
                 "MJPEG closes stalled responses and excessive headers",
                 "[cscore][mjpeg-server]") {
  auto stalled = Request("GET / HTTP/1.0\r\n\r\n", true);
  CHECK(stalled.attemptedWrite);
  CHECK(stalled.response.empty());
  auto oversized = Request(
      "GET / HTTP/1.0\r\nX-Test: " + std::string(16384, 'a') + "\r\n\r\n");
  CHECK_FALSE(oversized.attemptedWrite);
  CHECK(Request("GET / HTTP/1.0\n\n").response.starts_with("HTTP/1.0 200"));
}

TEST_CASE_METHOD(ServerTest, "MJPEG accepts zero for inherited dimensions",
                 "[cscore][mjpeg-server]") {
  server.SetSource(std::make_shared<RawSourceImpl>("test", logger, notifier,
                                                   telemetry, VideoMode{}));
  for (auto resolution : {"0x0", "320x0", "0x240"}) {
    auto result = Request(std::string{"GET /?action=command&resolution="} +
                          resolution + " HTTP/1.0\r\n\r\n");
    CHECK(result.response.starts_with("HTTP/1.0 200"));
    CHECK(result.response.contains("resolution: \"ok\""));
  }
}

TEST_CASE_METHOD(ServerTest, "MJPEG rejects invalid requested dimensions",
                 "[cscore][mjpeg-server]") {
  server.SetSource(std::make_shared<RawSourceImpl>("test", logger, notifier,
                                                   telemetry, VideoMode{}));
  for (auto resolution :
       {"65536x65536", "4097x4096", "8193x0", "0x8193", "-1x0", "0x-1", "0x"}) {
    auto result = Request(std::string{"GET /stream.mjpg?resolution="} +
                          resolution + " HTTP/1.0\r\n\r\n");
    CHECK(result.response.starts_with("HTTP/1.0 400"));
  }
}

TEST_CASE_METHOD(ServerTest,
                 "MJPEG detects disconnects when inherited dimensions exceed "
                 "the pixel limit",
                 "[cscore][mjpeg-server]") {
  auto source = std::make_shared<RawSourceImpl>("test", logger, notifier,
                                                telemetry, VideoMode{});
  server.SetSource(source);
  auto client = std::make_shared<ClientState>();
  auto stream = clients.Connect(
      "GET /stream.mjpg?resolution=8192x0 HTTP/1.0\r\n\r\n", false, client);

  std::vector<uint8_t> pixels(2049);
  WPI_RawFrame frame{};
  frame.pixelFormat = WPI_PIXFMT_GRAY;
  frame.data = pixels.data();
  frame.width = 1;
  frame.height = 1;
  frame.size = 1;
  auto deadline = std::chrono::steady_clock::now() + 5s;
  while (!client->receivedFrame &&
         std::chrono::steady_clock::now() < deadline) {
    source->PutFrame(frame);
    std::this_thread::sleep_for(5ms);
  }
  REQUIRE(client->receivedFrame.load());
  REQUIRE(source->GetNumSinksEnabled() == 1);

  // Keep valid source frames arriving so a timeout can't detect the disconnect.
  // The requested output now exceeds the limit at 8192 x 2049.
  frame.height = 2049;
  frame.size = pixels.size();
  client->disconnected = true;
  deadline = std::chrono::steady_clock::now() + 5s;
  while (stream.wait_for(5ms) != std::future_status::ready &&
         std::chrono::steady_clock::now() < deadline) {
    source->PutFrame(frame);
  }
  REQUIRE(stream.wait_for(0s) == std::future_status::ready);
  CHECK(stream.get().response.starts_with("HTTP/1.0 200"));
  CHECK(source->GetNumSinksEnabled() == 0);
}

TEST_CASE_METHOD(ServerTest,
                 "MJPEG keeps settings available at the stream limit",
                 "[cscore][mjpeg-server]") {
  auto source = std::make_shared<RawSourceImpl>("test", logger, notifier,
                                                telemetry, VideoMode{});
  server.SetSource(source);
  std::vector<std::future<Result>> streams;
  for (int i = 0; i < 10; ++i) {
    streams.emplace_back(clients.Connect("GET /stream.mjpg HTTP/1.0\r\n\r\n"));
  }
  auto deadline = std::chrono::steady_clock::now() + 5s;
  while (source->GetNumSinksEnabled() < 10 &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(5ms);
  }
  REQUIRE(source->GetNumSinksEnabled() == 10);
  CHECK(Request("GET /stream.mjpg HTTP/1.0\r\n\r\n")
            .response.starts_with("HTTP/1.0 503"));
  CHECK(Request("GET /settings.json HTTP/1.0\r\n\r\n")
            .response.starts_with("HTTP/1.0 200"));

  server.Stop();
  CHECK(source->GetNumSinksEnabled() == 0);
  for (auto& stream : streams) {
    CHECK(stream.get().response.starts_with("HTTP/1.0 200"));
  }
}

TEST_CASE_METHOD(ServerTest,
                 "MJPEG parameters only update known source properties",
                 "[cscore][mjpeg-server]") {
  auto source = std::make_shared<RawSourceImpl>("test", logger, notifier,
                                                telemetry, VideoMode{});
  server.SetSource(source);
  CS_Status status = CS_OK;
  int gain = source->CreateProperty("gain", CS_PROP_INTEGER, 0, 100, 1, 0, 0);
  auto before = source->EnumerateProperties(&status);
  auto result =
      Request("GET /?action=command&missing=3&gain=17 HTTP/1.0\r\n\r\n");
  CHECK(result.response.contains("missing: \"ignored\""));
  CHECK(source->GetProperty(gain, &status) == 17);

  // End the request after processing the stream parameter.
  auto stream =
      Request("GET /stream.mjpg?other=1&resolution=invalid HTTP/1.0\r\n\r\n");
  CHECK(stream.response.starts_with("HTTP/1.0 400"));
  CHECK(source->EnumerateProperties(&status) == before);
  auto settings = Request("GET /settings.json HTTP/1.0\r\n\r\n");
  CHECK(settings.response.contains("gain"));
  CHECK_FALSE(settings.response.contains("missing"));
  CHECK_FALSE(settings.response.contains("other"));

  // Local callers can still request a property before discovery.
  int pending = source->GetPropertyIndex("pending");
  REQUIRE(pending != 0);
  CHECK(source->FindPropertyIndex("pending") == 0);
  CHECK(source->CreateProperty("pending", CS_PROP_INTEGER, 0, 10, 1, 0, 0) ==
        pending);
  CHECK(source->FindPropertyIndex("pending") == pending);
}
