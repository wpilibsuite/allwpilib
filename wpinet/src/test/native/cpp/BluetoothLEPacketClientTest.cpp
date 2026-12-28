// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/net/BluetoothLEPacketClient.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "BluetoothAddress.hpp"
#include "BluetoothGattWriteQueue.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/net/uv/Timer.hpp"

using namespace wpi::net;

TEST_CASE("Bluetooth connections require six colon-separated octets",
          "[bluetooth]") {
  CHECK(detail::ParseBluetoothAddress("01:23:45:67:89:aB") ==
        0x0123456789abULL);
  CHECK(detail::ParseBluetoothAddress("00:00:00:00:00:00") == 0);
  CHECK_FALSE(detail::ParseBluetoothAddress("0123456789ab"));
  CHECK_FALSE(detail::ParseBluetoothAddress("012:3:45:67:89:ab"));
  CHECK_FALSE(detail::ParseBluetoothAddress("01:23:45:67:89:ag"));
}

TEST_CASE("Bluetooth service data UUIDs are in little-endian wire order",
          "[bluetooth]") {
  constexpr uint8_t bytes[] = {0x3f, 0x4a, 0x21, 0x0b, 0x3f, 0x2c, 0x6a, 0x9d,
                               0x5d, 0x48, 0xbd, 0xf7, 0x8a, 0xa2, 0x2e, 0x7d};
  CHECK(detail::FormatBluetoothServiceUuid(bytes) ==
        "7d2ea28a-f7bd-485d-9d6a-2c3f0b214a3f");
}

TEST_CASE("Bluetooth Service Data expands short UUIDs", "[bluetooth]") {
  constexpr uint8_t bytes[] = {0x0d, 0x18, 0x34, 0x12};
  CHECK(detail::ServiceDataUuid(std::span{bytes}.first(2)) ==
        "0000180d-0000-1000-8000-00805f9b34fb");
  CHECK(detail::ServiceDataUuid(bytes) ==
        "1234180d-0000-1000-8000-00805f9b34fb");
  CHECK(detail::ServiceDataUuid(std::span{bytes}.first(3)).empty());
}

TEST_CASE("Bluetooth scan responses merge values by canonical UUID",
          "[bluetooth]") {
  BluetoothLEDeviceInfo device;
  constexpr auto HEART = "0000180d-0000-1000-8000-00805f9b34fb";
  constexpr uint8_t primary[] = {0x0d, 0x18, 1};
  constexpr uint8_t response[] = {0x0d, 0x18, 0, 0, 2, 3};
  constexpr uint8_t xrp[] = {0x3f, 0x4a, 0x21, 0x0b, 0x3f, 0x2c,
                             0x6a, 0x9d, 0x5d, 0x48, 0xbd, 0xf7,
                             0x8a, 0xa2, 0x2e, 0x7d, 4};
  detail::MergeServiceData(device, 0x16, primary);
  CHECK(device.serviceData.at(HEART) == std::vector<uint8_t>{1});
  detail::MergeServiceData(device, 0x21, xrp);
  detail::MergeServiceData(device, 0x20, response);
  detail::MergeServiceData(device, 0x21, primary);
  detail::MergeServiceData(device, 0xff, primary);
  CHECK(device.serviceData.size() == 2);
  CHECK(device.serviceData.at(HEART) == std::vector<uint8_t>{2, 3});
  CHECK(device.serviceData.at("7d2ea28a-f7bd-485d-9d6a-2c3f0b214a3f") ==
        std::vector<uint8_t>{4});
}

TEST_CASE("GATT capacity is independent of outgoing packet limits",
          "[bluetooth]") {
  CHECK(detail::GattValueCapacity(0) == 0);
  CHECK(detail::GattValueCapacity(23) == 20);
  CHECK(detail::GattValueCapacity(95) == 92);
  CHECK(detail::GattValueCapacity(247) == 244);
  CHECK(detail::GattValueCapacity(515) == 512);
  CHECK(detail::GattValueCapacity(517) == 512);
}

TEST_CASE("Bluetooth discovery extracts addresses from Windows device IDs",
          "[bluetooth]") {
  CHECK(detail::ExtractBluetoothAddress("id#0123456789ab") ==
        "01:23:45:67:89:AB");
  CHECK(detail::ExtractBluetoothAddress("0123456789ab#fe:dc:ba:98:76:54") ==
        "FE:DC:BA:98:76:54");
  CHECK(detail::ExtractBluetoothAddress("0123456789abc#000000000001#") ==
        "00:00:00:00:00:01");
  CHECK(detail::ExtractBluetoothAddress("id#0123456789abc").empty());
}

TEST_CASE("Bluetooth GATT writes stay bounded until completion",
          "[bluetooth]") {
  detail::BluetoothGattWriteQueue queue;
  using Result = detail::BluetoothGattWriteQueue::Result;
  const uint8_t control[] = {1};
  uint8_t command[] = {2};
  REQUIRE(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
          Result::START);
  for (int i = 0; i < 100; ++i) {
    CHECK(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
          Result::FULL);
  }
  REQUIRE(queue.Submit(command, BluetoothPacketSendMode::QUEUED) ==
          Result::QUEUED);
  command[0] = 3;
  CHECK(queue.Submit(command, BluetoothPacketSendMode::QUEUED) == Result::FULL);
  CHECK(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
        Result::FULL);
  CHECK(queue.Complete() == std::vector<uint8_t>{2});
  CHECK(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
        Result::FULL);
  CHECK(queue.Submit(command, BluetoothPacketSendMode::QUEUED) == Result::FULL);
  CHECK(queue.Complete().empty());
  CHECK(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
        Result::START);
}

TEST_CASE("Bluetooth GATT discards an expired pending write", "[bluetooth]") {
  detail::BluetoothGattWriteQueue queue;
  using Result = detail::BluetoothGattWriteQueue::Result;
  const uint8_t control[] = {1};
  const uint8_t command[] = {2};
  REQUIRE(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
          Result::START);
  REQUIRE(queue.Submit(command, BluetoothPacketSendMode::QUEUED,
                       std::chrono::steady_clock::now()) == Result::QUEUED);
  CHECK(queue.Complete().empty());
  CHECK(queue.Submit(control, BluetoothPacketSendMode::BEST_EFFORT) ==
        Result::START);
}

TEST_CASE("Bluetooth destruction discards queued status callbacks",
          "[bluetooth]") {
  auto loop = uv::Loop::Create();
  int callbacks = 0;
  auto client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {}, [&](const auto&) { ++callbacks; });
  REQUIRE(client);
  BluetoothLEPacketClientConfig config;
  SECTION("Queued validation error") {}
  SECTION("Queued connection status") {
    config.address = "AA:BB:CC:DD:EE:01";
    config.psm = 0x81;
    config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
    config.gattControlCharacteristicUuid =
        "00000000-0000-0000-0000-000000000002";
    config.gattStatusCharacteristicUuid =
        "00000000-0000-0000-0000-000000000003";
  }
  std::thread worker{[&] {
    // Queue a status while the loop is stopped, then destroy the public client.
    client->Connect(config);
    client.reset();
  }};
  worker.join();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  // A canceled Windows discovery worker can still be returning from WinRT.
  loop->SetClosing();
  loop->Walk([](auto& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();
  CHECK(callbacks == 0);
}

TEST_CASE("Bluetooth teardown after loop destruction", "[bluetooth]") {
  auto loop = uv::Loop::Create();
  REQUIRE(loop);
  int callbacks = 0;
  auto client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {}, [&](const auto&) { ++callbacks; });
  REQUIRE(client);

  loop->SetClosing();
  loop->Walk([](uv::Handle& handle) { handle.Close(); });
  loop->Run();
  loop.reset();

  // Explicit disconnect and destruction can both outlive the loop. Neither
  // may publish a callback or access the destroyed loop.
  client->Disconnect();
  client.reset();
  CHECK(callbacks == 0);
}

TEST_CASE("Bluetooth creation on a closing loop", "[bluetooth]") {
  auto loop = uv::Loop::Create();
  REQUIRE(loop);
  loop->SetClosing();
  int callbacks = 0;
  auto client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {}, [&](const auto&) { ++callbacks; });
  CHECK_FALSE(client);
  CHECK(callbacks == 0);
}

TEST_CASE("Bluetooth destruction releases loop handles", "[bluetooth]") {
  auto loop = uv::Loop::Create();
  REQUIRE(loop);
  auto client = BluetoothLEPacketClient::Create(*loop, [](auto) {});
  REQUIRE(client);
  std::shared_ptr<uv::Timer> timer;

  SECTION("Before running the loop") {
    client.reset();
  }
  SECTION("From another thread") {
    std::thread worker{
        [client = std::move(client)]() mutable { client.reset(); }};
    worker.join();
  }
  SECTION("From a loop callback") {
    timer = uv::Timer::Create(loop);
    REQUIRE(timer);
    timer->timeout.connect([&] {
      client.reset();
      timer->Close();
    });
    timer->Start(uv::Timer::Time{0});
  }

  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }
  CHECK_FALSE(loop->IsAlive());
  int handles = 0;
  loop->Walk([&](auto& handle) {
    ++handles;
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  CHECK(handles == 0);
  loop->Run();
}

TEST_CASE("Bluetooth status callbacks discard stale snapshots", "[bluetooth]") {
  auto loop = uv::Loop::Create();
  std::vector<std::string> errors;
  bool callbacksOnLoop = true;
  std::shared_ptr<BluetoothLEPacketClient> client;
  client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {},
      [&](const auto& status) {
        callbacksOnLoop &= loop->GetThreadId() == std::this_thread::get_id();
        // Status callbacks must also permit querying the current status.
        client->GetStatus();
        errors.emplace_back(status.error);
      });
  REQUIRE(client);

  bool firstAccepted = true;
  bool secondAccepted = true;
  std::string expectedError;
  auto timer = uv::Timer::Create(loop);
  REQUIRE(timer);
  timer->timeout.connect([&] {
    // Queue an error from a caller thread while the loop is busy.
    std::thread worker{[&] { firstAccepted = client->Connect({}); }};
    worker.join();

    // This error is delivered inline on the loop before the queued error.
    // Neither invalid configuration attempts a Bluetooth connection.
    BluetoothLEPacketClientConfig config;
    config.address = "AA:BB:CC:DD:EE:FF";
    secondAccepted = client->Connect(config);
    expectedError = client->GetStatus().error;
    timer->Close();
  });
  timer->Start(uv::Timer::Time{0});
  for (int i = 0; i < 3; ++i) {
    loop->Run(uv::Loop::Mode::NO_WAIT);
  }

  client.reset();
  loop->Run(uv::Loop::Mode::NO_WAIT);
  loop->Walk([](uv::Handle& handle) {
    if (!handle.IsClosing()) {
      handle.Close();
    }
  });
  loop->Run();

  CHECK_FALSE(firstAccepted);
  CHECK_FALSE(secondAccepted);
  CHECK(callbacksOnLoop);
  REQUIRE(errors.size() == 1);
  CHECK_FALSE(expectedError.empty());
  CHECK(errors[0] == expectedError);
}

#if defined(_WIN32) || defined(__APPLE__) || defined(__linux__)
TEST_CASE("Bluetooth initial status callback can supersede pairing on connect",
          "[bluetooth]") {
  bool replace = false;
  bool rejectConfig = false;
  std::string reason = "Cancelled";
  SECTION("Cancel") {}
  SECTION("Cancel with empty status") {
    reason.clear();
  }
  SECTION("Replace and cancel") {
    replace = true;
  }
  SECTION("Reject invalid configuration and cancel") {
    rejectConfig = true;
  }

  auto loop = uv::Loop::Create();
  REQUIRE(loop);
  BluetoothLEPacketClientConfig config;
  config.address = "AA:BB:CC:DD:EE:01";
  config.preferL2CAP = false;
  config.pairOnConnect = true;
  config.gattServiceUuid = "00000000-0000-0000-0000-000000000001";
  config.gattControlCharacteristicUuid = "00000000-0000-0000-0000-000000000002";
  config.gattStatusCharacteristicUuid = "00000000-0000-0000-0000-000000000003";
  bool firstAccepted = false;
  bool replacementAccepted = false;
  bool canceled = false;
  bool rejectedConfigPreservedState = false;
  int connectingCallbacks = 0;
  std::shared_ptr<BluetoothLEPacketClient> client;
  client = BluetoothLEPacketClient::Create(
      *loop, [](auto) {},
      [&](const auto& status) {
        if (status.connecting && status.error.empty()) {
          ++connectingCallbacks;
          if (rejectConfig) {
            auto before = client->GetStatus();
            bool accepted = client->Connect({});
            auto after = client->GetStatus();
            rejectedConfigPreservedState =
                !accepted && after.connecting && !after.connected &&
                after.status == before.status &&
                after.targetAddress == before.targetAddress &&
                after.transport == before.transport && !after.error.empty();
          }
          if (replace && connectingCallbacks == 1) {
            auto next = config;
            next.address = "AA:BB:CC:DD:EE:02";
            replacementAccepted = client->Connect(next);
          } else {
            client->Disconnect(reason);
          }
        } else if (status.status == reason) {
          canceled = true;
          loop->Stop();
        }
      });
  REQUIRE(client);

  auto starter = uv::Timer::Create(loop);
  REQUIRE(starter);
  starter->timeout.connect([&] {
    firstAccepted = client->Connect(config);
    starter->Close();
  });
  starter->Start(uv::Timer::Time{0});
  auto deadline = uv::Timer::Create(loop);
  REQUIRE(deadline);
  deadline->timeout.connect([&] { loop->Stop(); });
  deadline->Start(uv::Timer::Time{30000});
  loop->Run();
  auto status = client->GetStatus();

  deadline->Close();
  client.reset();
  // The client schedules its shutdown on the loop and closes its own handles.
  loop->Run();

  CHECK(firstAccepted);
  CHECK(replacementAccepted == replace);
  CHECK(connectingCallbacks == (replace ? 2 : 1));
  CHECK(canceled);
  CHECK(rejectedConfigPreservedState == rejectConfig);
  CHECK_FALSE(status.connected);
  CHECK_FALSE(status.connecting);
  CHECK(status.status == reason);
}
#endif
