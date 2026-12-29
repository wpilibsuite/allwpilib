// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/xrp/XRP.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstdint>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/hal/HAL.h"
#include "wpi/hal/IMU.h"
#include "wpi/hal/Ports.h"
#include "wpi/hal/Power.h"
#include "wpi/hal/QuadratureEncoder.h"
#include "wpi/hal/SimDevice.h"
#include "wpi/hal/simulation/AnalogInData.h"
#include "wpi/hal/simulation/DIOData.h"
#include "wpi/hal/simulation/DriverStationData.h"
#include "wpi/hal/simulation/IMUData.h"
#include "wpi/hal/simulation/QuadratureEncoderData.h"
#include "wpi/hal/simulation/SimDeviceData.h"
#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/halsim/xrp/HALSimXRP.hpp"
#include "wpi/net/EventLoopRunner.hpp"
#include "wpi/util/Endian.hpp"

using namespace wpilibxrp;

namespace wpilibxrp {

struct HALSimXRPTest {
  using StartupGate = HALSimXRP::StartupGate;
  static void SimulateDisabledSubmission(HALSimXRP& client) {
    REQUIRE(client.m_startupGate.sawDisabled);
    client.m_startupGate.submitted = true;
  }
  static auto Config(XRPBluetoothAddressType type) {
    return HALSimXRP::MakeBluetoothConfig("11:22:33:44:55:66", type);
  }
  static void BeginStartupCheck(HALSimXRP& client) {
    auto& status = client.m_status;
    status.targetAddress = client.m_targetAddress = "11:22:33:44:55:AB";
    status.addressType = client.m_targetAddressType =
        XRPBluetoothAddressType::PUBLIC;
    status.targetName = client.m_targetName = "Blue";
    status.targetConfigured = true;
    status.connecting = true;
    status.checkingAvailability = true;
  }

  static auto AvailabilityId(HALSimXRP& client) {
    return client.m_availabilityId;
  }

  static auto ScanTimeout(HALSimXRP& client) {
    std::scoped_lock lock(client.m_statusMutex);
    return client.GetAvailabilityScanTimeout();
  }

  static void ExpireCheck(HALSimXRP& client, uint64_t id) {
    client.FinishAvailabilityCheck(id, {});
  }

  static void FinishStartupCheck(
      HALSimXRP& client, const wpi::net::BluetoothLEDeviceScanResult& scan) {
    client.FinishAvailabilityCheck(client.m_availabilityId, scan);
  }

  // Exercise the real timer and packet parser without a Bluetooth adapter.
  static std::future<bool> AwaitIdentify(
      HALSimXRP& client, std::chrono::steady_clock::time_point deadline) {
    auto result = std::make_shared<std::promise<bool>>();
    auto future = result->get_future();
    client.m_pendingCommandResult = result;
    client.m_pendingCommandSeq = 7;
    client.m_pendingCommandFieldMask = CONTROL_IDENTIFY;
    client.m_pendingCommandDeadline = deadline;
    client.ArmCommandTimeout();
    return future;
  }

  static void ExpireCommandDeadline(HALSimXRP& client) {
    client.m_pendingCommandDeadline =
        (std::chrono::steady_clock::time_point::min)();
  }
};

}  // namespace wpilibxrp

namespace {

TEST_CASE("XRP startup waits for an ordered disabled control", "[xrp]") {
  using Mode = wpi::net::BluetoothPacketSendMode;
  HALSimXRPTest::StartupGate gate;
  bool enabled = true;
  CHECK(gate.Prepare(enabled) == Mode::BEST_EFFORT);
  CHECK_FALSE(enabled);
  enabled = true;  // A forced disabled packet was not a disabled DS cycle.
  CHECK(gate.Prepare(enabled) == Mode::BEST_EFFORT);
  CHECK_FALSE(enabled);

  enabled = false;
  CHECK(gate.Prepare(enabled) == Mode::QUEUED);
  // The slot is occupied by a label. Only one disabled cycle occurs.
  enabled = true;
  CHECK(gate.Prepare(enabled) == Mode::QUEUED);
  CHECK_FALSE(enabled);
  gate.submitted = true;
  enabled = true;
  CHECK(gate.Prepare(enabled) == Mode::BEST_EFFORT);
  CHECK(enabled);
  gate = {};  // Reconnect must require another disabled cycle.
  CHECK(gate.Prepare(enabled) == Mode::BEST_EFFORT);
  CHECK_FALSE(enabled);
}

struct HALSimulationTest {
  HALSimulationTest() {
    ResetIMU();
    HALSIM_ResetSimDeviceData();
    HALSIM_ResetDriverStationData();
    HALSIM_ResetSystemcoreData();
    for (int i = 0; i < HAL_GetNumDigitalChannels(); ++i) {
      HALSIM_ResetDIOData(i);
    }
    for (int i = 0; i < HAL_GetNumAnalogInputs(); ++i) {
      HALSIM_ResetAnalogInData(i);
    }
    for (int i = 0; i < HAL_GetNumQuadratureEncoders(); ++i) {
      HALSIM_ResetQuadratureEncoderData(i);
    }
  }

  ~HALSimulationTest() {
    HALSIM_ResetSimDeviceData();
    HALSIM_ResetSystemcoreData();
    ResetIMU();
  }

  void ResetIMU() {
    HALSIM_SetIMUAngleX(0);
    HALSIM_SetIMUAngleY(0);
    HALSIM_SetIMUAngleZ(0);
    HALSIM_SetIMUGyroRateX(0);
    HALSIM_SetIMUGyroRateY(0);
    HALSIM_SetIMUGyroRateZ(0);
    HALSIM_SetIMUAccelX(0);
    HALSIM_SetIMUAccelY(0);
    HALSIM_SetIMUAccelZ(0);
    HALSIM_SetIMUYaw(0);
  }
};

struct TestQuadratureEncoder {
  TestQuadratureEncoder(int channelA, int channelB) {
    int32_t status = 0;
    handle = HAL_InitializeQuadratureEncoder(
        channelA, channelB, false, HAL_QUADRATURE_ENCODER_4X_ENCODING, &status);
    REQUIRE(status == 0);
    index = HALSIM_FindQuadratureEncoderForChannel(channelA);
    REQUIRE(index >= 0);
  }

  ~TestQuadratureEncoder() { HAL_FreeQuadratureEncoder(handle); }

  HAL_QuadratureEncoderHandle handle;
  int index;
};

HAL_SimValueHandle SetSimOutput(const char* deviceName, const char* valueName,
                                double value) {
  auto device = HALSIM_GetSimDeviceHandle(deviceName);
  if (!device) {
    device = HAL_CreateSimDevice(deviceName);
  }
  auto handle = HALSIM_GetSimValueHandle(device, valueName);
  if (!handle) {
    handle = HAL_CreateSimValueDouble(device, valueName, HAL_SIM_VALUE_OUTPUT,
                                      value);
  } else {
    HAL_SetSimValueDouble(handle, value);
  }
  return handle;
}

void ReceiveSequence(XRP& xrp, uint16_t seq) {
  std::array<uint8_t, 5> packet{static_cast<uint8_t>(seq >> 8),
                                static_cast<uint8_t>(seq), 0, 0, 0};
  xrp.HandleXRPUpdate(packet);
}

std::vector<uint8_t> MakeStatus(uint16_t seq, uint16_t mask,
                                std::initializer_list<uint8_t> payload) {
  std::vector<uint8_t> result(PACKET_HEADER_SIZE + payload.size());
  result[0] = static_cast<uint8_t>(seq >> 8);
  result[1] = static_cast<uint8_t>(seq);
  result[2] = 0;
  result[3] = static_cast<uint8_t>(mask >> 8);
  result[4] = static_cast<uint8_t>(mask);
  std::copy(payload.begin(), payload.end(),
            result.begin() + PACKET_HEADER_SIZE);
  return result;
}

std::vector<uint8_t> MakeControl(XRP& xrp, std::string_view name = {},
                                 bool identify = false) {
  wpi::util::SmallVector<wpi::net::uv::Buffer, 4> buffers;
  {
    wpi::net::raw_uv_ostream stream{buffers, 512};
    if (identify) {
      xrp.SetupIdentifyBuffer(stream);
    } else if (name.empty()) {
      xrp.SetupXRPSendBuffer(stream);
    } else {
      xrp.SetupRenameDeviceBuffer(stream, name);
    }
  }
  std::vector<uint8_t> packet;
  for (auto& buffer : buffers) {
    auto bytes = buffer.bytes();
    packet.insert(packet.end(), bytes.begin(), bytes.end());
    buffer.Deallocate();
  }
  return packet;
}

}  // namespace

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP accepts status gaps across sequence rollover", "[xrp]") {
  XRP xrp;
  ReceiveSequence(xrp, 65532);
  ReceiveSequence(xrp, 1);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 1);
  ReceiveSequence(xrp, 65535);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 1);
  ReceiveSequence(xrp, 2);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 2);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP ignores duplicate stale and ambiguous status sequences",
                 "[xrp]") {
  XRP xrp;
  ReceiveSequence(xrp, 10);
  auto first = xrp.GetDataSnapshot().status.packet.lastUpdate;
  for (uint16_t seq : {10, 9, 65535, 32778}) {
    ReceiveSequence(xrp, seq);
    CHECK(xrp.GetDataSnapshot().status.packet.sequence == 10);
    CHECK(xrp.GetDataSnapshot().status.packet.lastUpdate == first);
  }
  ReceiveSequence(xrp, 32777);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 32777);
  xrp.ResetStatusPacketSequence();
  ReceiveSequence(xrp, 0);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 0);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP malformed status does not consume a sequence", "[xrp]") {
  XRP xrp;
  ReceiveSequence(xrp, 1);
  std::array<uint8_t, 5> unknownField{0, 2, 0, 0x80, 0};
  std::array<uint8_t, 5> missingEncoder{0, 2, 0, 0, 1};
  std::array<uint8_t, 6> extraPayload{0, 2, 0, 0, 0, 0};
  xrp.HandleXRPUpdate(unknownField);
  xrp.HandleXRPUpdate(missingEncoder);
  xrp.HandleXRPUpdate(extraPayload);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 1);
  ReceiveSequence(xrp, 2);
  CHECK(xrp.GetDataSnapshot().status.packet.sequence == 2);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP reads command acknowledgement status packets", "[xrp]") {
  XRP xrp;
  auto ack =
      MakeStatus(1, STATUS_COMMAND_ACK, {0, 7, 0x80, 0, COMMAND_ACK_SUCCESS});
  CHECK(xrp.HandleXRPUpdate(ack));
  auto snapshot = xrp.GetDataSnapshot();
  REQUIRE(snapshot.status.commandAck.present);
  CHECK(snapshot.status.commandAck.value.controlSeq == 7);
  CHECK(snapshot.status.commandAck.value.controlFieldMask ==
        CONTROL_DEVICE_NAME);
  CHECK(snapshot.status.commandAck.value.result == COMMAND_ACK_SUCCESS);

  auto firstUpdate = snapshot.status.commandAck.lastUpdate;
  CHECK_FALSE(xrp.HandleXRPUpdate(ack));
  snapshot = xrp.GetDataSnapshot();
  CHECK(snapshot.status.commandAck.lastUpdate == firstUpdate);

  auto rejected =
      MakeStatus(2, STATUS_COMMAND_ACK, {0, 8, 0x80, 0, COMMAND_ACK_REJECTED});
  CHECK(xrp.HandleXRPUpdate(rejected));
  snapshot = xrp.GetDataSnapshot();
  CHECK(snapshot.status.commandAck.value.controlSeq == 8);
  CHECK(snapshot.status.commandAck.value.result == COMMAND_ACK_REJECTED);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP encoder update preserves count and signed period",
                 "[xrp]") {
  XRP xrp;
  TestQuadratureEncoder other{0, 1};
  TestQuadratureEncoder encoder{4, 5};
  HALSIM_SetQuadratureEncoderDistancePerPulse(encoder.index, 0.25);
  // Firmware encoding: count -42, period 500 us, reverse direction.
  std::array<uint8_t, 13> packet{0,    1,    0, 0, 1, 0xff, 0xff,
                                 0xff, 0xd6, 0, 0, 3, 0xe8};
  xrp.HandleXRPUpdate(packet);
  CHECK(HALSIM_GetQuadratureEncoderCount(encoder.index) == -42);
  CHECK(HALSIM_GetQuadratureEncoderRate(encoder.index) ==
        Catch::Approx(-500.0));
  CHECK_FALSE(HALSIM_GetQuadratureEncoderDirection(encoder.index));

  packet[1] = 2;
  packet[12] = 0xe9;
  xrp.HandleXRPUpdate(packet);
  CHECK(HALSIM_GetQuadratureEncoderRate(encoder.index) == Catch::Approx(500.0));
  CHECK(HALSIM_GetQuadratureEncoderDirection(encoder.index));

  packet[1] = 3;
  for (int i = 9; i < 13; ++i) {
    packet[i] = 0xff;
  }
  xrp.HandleXRPUpdate(packet);
  CHECK(HALSIM_GetQuadratureEncoderCount(encoder.index) == -42);
  CHECK(HALSIM_GetQuadratureEncoderRate(encoder.index) == 0.0);
  int32_t status = 0;
  CHECK(HAL_GetQuadratureEncoderStopped(encoder.handle, &status));
  CHECK(status == 0);
  for (uint8_t bit : {0, 1}) {
    ++packet[1];
    std::fill(packet.begin() + 9, packet.end(), 0);
    packet[12] = bit;
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK_FALSE(xrp.GetDataSnapshot().status.encoders[0].value.periodValid);
    CHECK(HALSIM_GetQuadratureEncoderRate(encoder.index) == 0.0);
  }
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP requires an attached, enabled DS without E-stop",
                 "[xrp]") {
  XRP xrp;
  for (bool attached : {false, true}) {
    for (bool enabled : {false, true}) {
      for (bool stopped : {false, true}) {
        HALSIM_SetDriverStationDsAttached(attached);
        HALSIM_SetDriverStationEnabled(enabled);
        HALSIM_SetDriverStationEStop(stopped);
        bool expected = attached && enabled && !stopped;
        CHECK(MakeControl(xrp)[2] == static_cast<uint8_t>(expected));
        CHECK(xrp.GetDataSnapshot().control.enabled == expected);
      }
    }
  }
}

TEST_CASE_METHOD(HALSimulationTest, "XRP preserves whole servo degrees",
                 "[xrp]") {
  XRP xrp;
  for (int degrees = 0; degrees <= 180; ++degrees) {
    SetSimOutput("XRPServo:servo1", "position", degrees / 180.0);
    CHECK(MakeControl(xrp)[13] == degrees);
  }
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP control and rename use the firmware wire format",
                 "[xrp]") {
  XRP xrp;
  HALSIM_SetDriverStationDsAttached(true);
  HALSIM_SetDriverStationEnabled(true);
  const std::array motors{"XRPMotor:motorL", "XRPMotor:motorR",
                          "XRPMotor:motor3", "XRPMotor:motor4"};
  const std::array servos{"XRPServo:servo1", "XRPServo:servo2",
                          "XRPServo:servo3", "XRPServo:servo4"};
  for (int i = 0; i < 4; ++i) {
    SetSimOutput(motors[i], "throttle", i % 2 ? -1.0 : 1.0);
    SetSimOutput(servos[i], "position", i % 2 ? 1.0 : 0.0);
  }
  HALSIM_SetDIOInitialized(1, true);
  HALSIM_SetDIOIsInput(1, false);
  HALSIM_SetDIOValue(1, true);
  const std::vector<uint8_t> expected{0,    0, 1,   1,    0xff, 0, 0xff,
                                      0xff, 1, 0,   0xff, 0xff, 1, 0,
                                      180,  0, 180, 2,    2};
  CHECK(MakeControl(xrp) == expected);
  const std::vector<uint8_t> rename{0, 1, 1, 0x80, 0, 3, 'X', 'R', 'P'};
  CHECK(MakeControl(xrp, "XRP") == rename);
  auto next = MakeControl(xrp);
  CHECK(next[0] == 0);
  CHECK(next[1] == 2);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP encodes non-finite actuator values as zero", "[xrp]") {
  XRP xrp;
  for (double value : {std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::infinity(),
                       -std::numeric_limits<double>::infinity()}) {
    SetSimOutput("XRPMotor:motorL", "throttle", value);
    SetSimOutput("XRPServo:servo1", "position", value);
    auto packet = MakeControl(xrp);
    REQUIRE(packet.size() == PACKET_HEADER_SIZE + 4 * 2 + 2);
    CHECK(packet[5] == 0);
    CHECK(packet[6] == 0);
    CHECK(packet[13] == 0);
  }

  SetSimOutput("XRPMotor:motorL", "throttle", 0.5);
  SetSimOutput("XRPServo:servo1", "position", 0.5);
  auto packet = MakeControl(xrp);
  CHECK(packet[5] == 0);
  CHECK(packet[6] == 127);
  CHECK(packet[13] == 90);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP computer labels are isolated sequenced commands",
                 "[xrp]") {
  XRP xrp;
  CHECK(xrp.MakeClientLabelPacket("123456789").empty());
  CHECK(xrp.MakeClientLabelPacket("A\nB").empty());
  CHECK(xrp.MakeClientLabelPacket("\xc3\xa9").empty());
  CHECK(xrp.MakeClientLabelPacket("Table 07") ==
        std::vector<uint8_t>{0, 0, 0, 2, 0, 8, 'T', 'a', 'b', 'l', 'e', ' ',
                             '0', '7'});
  CHECK(xrp.MakeClientLabelPacket("") ==
        std::vector<uint8_t>{0, 1, 0, 2, 0, 0});
  auto control = MakeControl(xrp);
  REQUIRE(control.size() >= 5);
  CHECK(control[1] == 2);
  CHECK((control[3] & 2) == 0);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP identify uses an isolated sequenced command", "[xrp]") {
  XRP xrp;
  CHECK(MakeControl(xrp, {}, true) == std::vector<uint8_t>{0, 0, 0, 0x40, 0});
  HALSIM_SetDriverStationDsAttached(true);
  HALSIM_SetDriverStationEnabled(true);
  SetSimOutput("XRPMotor:motorL", "throttle", 0.5);
  auto control = MakeControl(xrp);
  CHECK(MakeControl(xrp, {}, true) == std::vector<uint8_t>{0, 2, 1, 0x40, 0});
  auto next = MakeControl(xrp);
  REQUIRE(next.size() == control.size());
  CHECK(next[1] == 3);
  CHECK(std::equal(next.begin() + 2, next.end(), control.begin() + 2));
  CHECK(MakeControl(xrp, "XRP") ==
        std::vector<uint8_t>{0, 4, 1, 0x80, 0, 3, 'X', 'R', 'P'});
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP identify acknowledgement accompanies sensor telemetry",
                 "[xrp]") {
  XRP xrp;
  auto packet = MakeStatus(
      10,
      STATUS_DIO | STATUS_INPUT_VOLTAGE | STATUS_TIMING | STATUS_COMMAND_ACK,
      {1, 1, 0x19, 0xfc, 0, 7, 0, 10, 0x12, 0x34, 0x40, 0,
       COMMAND_ACK_SUCCESS});
  auto truncated = packet;
  truncated.pop_back();
  CHECK_FALSE(xrp.HandleXRPUpdate(truncated));
  CHECK(xrp.HandleXRPUpdate(packet));
  auto snapshot = xrp.GetDataSnapshot();
  CHECK(snapshot.status.digitalInputs[0].present);
  CHECK(snapshot.status.digitalInputs[0].value);
  REQUIRE(snapshot.status.inputVoltage.present);
  CHECK(snapshot.status.inputVoltage.value == Catch::Approx(6.652));
  REQUIRE(snapshot.status.commandAck.present);
  CHECK(snapshot.status.commandAck.value.controlSeq == 0x1234);
  CHECK(snapshot.status.commandAck.value.controlFieldMask == CONTROL_IDENTIFY);
  CHECK(snapshot.status.commandAck.value.result == COMMAND_ACK_SUCCESS);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP control reads current HAL state and device lifetimes",
                 "[xrp]") {
  XRP xrp;
  auto defaults = MakeControl(xrp);
  CHECK(defaults[2] == 0);
  CHECK(defaults[3] == 0);
  CHECK(defaults[4] == 0x3f);
  CHECK(defaults[13] == 90);
  CHECK(defaults[14] == 90);

  auto motor = SetSimOutput("XRPMotor:motorL", "throttle", 0.5);
  SetSimOutput("XRPServo:servo3", "position", 0.25);
  HALSIM_SetDriverStationDsAttached(true);
  HALSIM_SetDriverStationEnabled(true);
  HALSIM_SetDIOInitialized(1, true);
  HALSIM_SetDIOIsInput(1, false);
  HALSIM_SetDIOValue(1, true);
  auto first = MakeControl(xrp);
  CHECK(first[2] == 1);
  CHECK(first[3] == 1);
  CHECK(first[4] == 0x7f);
  CHECK(first[6] == 127);
  CHECK(first[15] == 45);
  CHECK(first[16] == 2);
  CHECK(first[17] == 2);

  HAL_SetSimValueDouble(motor, -0.5);
  HALSIM_SetDriverStationEnabled(false);
  HALSIM_SetDIOIsInput(1, true);
  HAL_FreeSimDevice(HALSIM_GetSimDeviceHandle("XRPServo:servo3"));
  auto second = MakeControl(xrp);
  CHECK(second[2] == 0);
  CHECK(second[3] == 0);
  CHECK(second[4] == 0x3f);
  CHECK(second[5] == 0xff);
  CHECK(second[6] == 0x81);

  HAL_FreeSimDevice(HALSIM_GetSimDeviceHandle("XRPMotor:motorL"));
  CHECK(MakeControl(xrp)[6] == 0);
  SetSimOutput("XRPMotor:motorL", "throttle", 1.0);
  CHECK(MakeControl(xrp)[6] == 255);

  HALSIM_SetDIOIsInput(1, false);
  HALSIM_SetDIOInitialized(1, false);
  CHECK(MakeControl(xrp)[3] == 0);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP status writes digital and analog HAL inputs", "[xrp]") {
  XRP xrp;
  HALSIM_SetDIOInitialized(0, true);
  HALSIM_SetDIOIsInput(0, true);
  HALSIM_SetDIOValue(0, false);
  HALSIM_SetDIOInitialized(1, true);
  HALSIM_SetDIOIsInput(1, false);
  HALSIM_SetDIOValue(1, true);
  HALSIM_SetDIOInitialized(2, true);
  HALSIM_SetDIOValue(2, false);

  auto packet = MakeStatus(
      1, STATUS_DIO | STATUS_ANALOG_0 | STATUS_ANALOG_1 | STATUS_ANALOG_2,
      {3, 1, 0, 0, 0x80, 0, 0xff, 0xff});
  REQUIRE(xrp.HandleXRPUpdate(packet));
  CHECK(HALSIM_GetDIOValue(0));
  CHECK(HALSIM_GetDIOValue(1));
  CHECK_FALSE(HALSIM_GetDIOValue(2));
  CHECK(HALSIM_GetAnalogInVoltage(0) == 0.0);
  CHECK(HALSIM_GetAnalogInVoltage(1) == Catch::Approx(2.500038));
  CHECK(HALSIM_GetAnalogInVoltage(2) == 5.0);

  HALSIM_SetDIOValue(0, false);
  HALSIM_SetAnalogInVoltage(2, 1.0);
  CHECK_FALSE(xrp.HandleXRPUpdate(packet));
  CHECK_FALSE(HALSIM_GetDIOValue(0));
  CHECK(HALSIM_GetAnalogInVoltage(2) == 1.0);
  packet[1] = 2;
  packet.pop_back();
  CHECK_FALSE(xrp.HandleXRPUpdate(packet));
  CHECK_FALSE(HALSIM_GetDIOValue(0));
  CHECK(HALSIM_GetAnalogInVoltage(2) == 1.0);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP input voltage updates HAL battery voltage and GUI data",
                 "[xrp]") {
  XRP xrp;
  CHECK_FALSE(xrp.GetDataSnapshot().status.inputVoltage.present);
  HALSIM_SetAnalogInVoltage(3, 2.0);
  // 7.25 V in millivolts, alongside a 5 V analog input.
  auto packet = MakeStatus(1, STATUS_ANALOG_2 | STATUS_INPUT_VOLTAGE,
                           {0xff, 0xff, 0x1c, 0x52});
  REQUIRE(xrp.HandleXRPUpdate(packet));
  auto voltage = xrp.GetDataSnapshot().status.inputVoltage;
  REQUIRE(voltage.present);
  CHECK(voltage.value == 7.25f);
  CHECK(voltage.lastUpdate >= xrp.GetDataSnapshot().status.packet.lastUpdate);
  CHECK(HALSIM_GetAnalogInVoltage(2) == 5.0);
  CHECK(HALSIM_GetAnalogInVoltage(3) == 2.0);
  int32_t status = 0;
  // RobotController.getBatteryVoltage() reads this HAL entry point.
  CHECK(HAL_GetVinVoltage(&status) == 7.25);
  CHECK(status == 0);

  uint16_t seq = 2;
  for (uint16_t millivolts : {0, 13300, 65535}) {
    packet = MakeStatus(seq++, STATUS_INPUT_VOLTAGE,
                        {static_cast<uint8_t>(millivolts >> 8),
                         static_cast<uint8_t>(millivolts)});
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK(HAL_GetVinVoltage(&status) == Catch::Approx(millivolts / 1000.0));
    CHECK(xrp.GetDataSnapshot().status.inputVoltage.value ==
          Catch::Approx(millivolts / 1000.0));
  }
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP decodes a full sensor status with voltage timing and ACK",
                 "[xrp]") {
  XRP xrp;
  // Full wire layout: sensors through byte 80, VIN at 81, timing at 83,
  // and the five-byte command ACK at 87.
  std::vector<uint8_t> packet(92);
  packet[1] = 1;
  packet[3] = 0x1f;
  packet[4] = 0xff;
  packet[81] = 0x19;
  packet[82] = 0xfc;
  packet[84] = 7;
  packet[86] = 10;
  packet[87] = 0x12;
  packet[88] = 0x34;
  packet[89] = 0x40;
  packet[91] = COMMAND_ACK_SUCCESS;
  for (size_t size = 0; size < packet.size(); ++size) {
    CHECK_FALSE(xrp.HandleXRPUpdate(std::span{packet}.first(size)));
  }
  CHECK_FALSE(xrp.GetDataSnapshot().status.inputVoltage.present);
  CHECK(HALSIM_GetSystemcoreVInVoltage() == 12.0);
  REQUIRE(xrp.HandleXRPUpdate(packet));
  auto snapshot = xrp.GetDataSnapshot();
  CHECK(snapshot.status.analogInputs[2].present);
  CHECK(snapshot.status.analogInputs[2].value == 0.0f);
  CHECK(snapshot.status.inputVoltage.value == Catch::Approx(6.652));
  CHECK(HALSIM_GetSystemcoreVInVoltage() == Catch::Approx(6.652));
  CHECK(snapshot.status.commandAck.value.controlSeq == 0x1234);
  CHECK(snapshot.status.commandAck.value.controlFieldMask == CONTROL_IDENTIFY);
  CHECK(snapshot.status.commandAck.value.result == COMMAND_ACK_SUCCESS);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP rejects malformed and stale input voltage updates",
                 "[xrp]") {
  XRP xrp;
  REQUIRE(
      xrp.HandleXRPUpdate(MakeStatus(10, STATUS_INPUT_VOLTAGE, {0x1c, 0x52})));
  auto voltage = xrp.GetDataSnapshot().status.inputVoltage;
  for (uint16_t seq : {9, 10}) {
    CHECK_FALSE(
        xrp.HandleXRPUpdate(MakeStatus(seq, STATUS_INPUT_VOLTAGE, {0, 0})));
  }
  for (auto packet : {MakeStatus(11, STATUS_INPUT_VOLTAGE, {}),
                      MakeStatus(11, STATUS_INPUT_VOLTAGE, {0}),
                      MakeStatus(11, STATUS_INPUT_VOLTAGE, {0, 0, 0})}) {
    CHECK_FALSE(xrp.HandleXRPUpdate(packet));
  }
  CHECK(HALSIM_GetSystemcoreVInVoltage() == 7.25);
  CHECK(xrp.GetDataSnapshot().status.inputVoltage.lastUpdate ==
        voltage.lastUpdate);
  // An ACK-only packet has no voltage sample.
  REQUIRE(xrp.HandleXRPUpdate(MakeStatus(
      11, STATUS_COMMAND_ACK, {0, 7, 0x80, 0, COMMAND_ACK_SUCCESS})));
  CHECK(HALSIM_GetSystemcoreVInVoltage() == 7.25);
  CHECK(xrp.GetDataSnapshot().status.inputVoltage.lastUpdate ==
        voltage.lastUpdate);
  xrp.ResetStatusPacketSequence();
  REQUIRE(
      xrp.HandleXRPUpdate(MakeStatus(0, STATUS_INPUT_VOLTAGE, {0x19, 0xfc})));
  CHECK(HALSIM_GetSystemcoreVInVoltage() == Catch::Approx(6.652));
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP Bluetooth sensor status reaches the onboard IMU",
                 "[xrp]") {
  XRP xrp;
  auto other = HAL_CreateSimDevice("Gyro:Other");
  auto otherAngle =
      HAL_CreateSimValueDouble(other, "angle_z", HAL_SIM_VALUE_INPUT, 7.0);
  auto packet = MakeStatus(1, STATUS_GYRO | STATUS_ACCEL, {});
  for (float value :
       {90.0f, -180.0f, 270.0f, 30.0f, -45.0f, 450.0f, -0.5f, 0.25f, 1.0f}) {
    std::array<uint8_t, 4> bytes;
    wpi::util::support::endian::write32be(bytes.data(),
                                          std::bit_cast<uint32_t>(value));
    packet.insert(packet.end(), bytes.begin(), bytes.end());
  }
  auto truncated = packet;
  truncated.pop_back();
  CHECK_FALSE(xrp.HandleXRPUpdate(truncated));
  int32_t status = 0;
  HAL_EulerAngles3d angles;
  HAL_Acceleration3d accel;
  HAL_GetIMUEulerAnglesFlat(&angles, &status);
  HAL_GetIMUAcceleration(&accel, &status);
  CHECK(angles.x == 0);
  CHECK(accel.x == 0);
  // Onboard sensor data does not require allocating a SimDevice.
  REQUIRE(xrp.HandleXRPUpdate(packet));
  HAL_GetIMUEulerAnglesFlat(&angles, &status);
  CHECK(angles.x == Catch::Approx(std::numbers::pi / 6));
  CHECK(angles.y == Catch::Approx(-std::numbers::pi / 4));
  CHECK(angles.z == Catch::Approx(2.5 * std::numbers::pi));
  int64_t timestamp = 0;
  CHECK(HAL_GetIMUYawFlat(&timestamp) == angles.z);
  HAL_GyroRate3d rates;
  HAL_GetIMUGyroRates(&rates, &status);
  CHECK(rates.x == Catch::Approx(std::numbers::pi / 2));
  CHECK(rates.y == Catch::Approx(-std::numbers::pi));
  CHECK(rates.z == Catch::Approx(1.5 * std::numbers::pi));
  HAL_GetIMUAcceleration(&accel, &status);
  CHECK(accel.x == Catch::Approx(-4.903325));
  CHECK(accel.y == Catch::Approx(2.4516625));
  CHECK(accel.z == Catch::Approx(9.80665));
  auto snapshot = xrp.GetDataSnapshot();
  CHECK(snapshot.status.gyro.value.angle.z == 450.0f);
  CHECK(snapshot.status.accel.value.z == 1.0f);
  CHECK(HAL_GetSimValueDouble(otherAngle) == 7.0);
  CHECK(status == 0);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP encoder resets and reallocations preserve HAL counts",
                 "[xrp]") {
  XRP xrp;
  auto packet =
      MakeStatus(1, STATUS_QUADRATURE_ENCODER_0, {0, 0, 0, 42, 0, 0, 3, 0xe9});
  {
    // Channel order can be reversed; HAL allocation index is independent of
    // the XRP encoder ID.
    TestQuadratureEncoder other{0, 1};
    TestQuadratureEncoder encoder{5, 4};
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK(HALSIM_GetQuadratureEncoderCount(encoder.index) == 42);
    CHECK(HALSIM_GetQuadratureEncoderCount(other.index) == 0);
    int32_t status = 0;
    HAL_ResetQuadratureEncoder(encoder.handle, &status);
    REQUIRE(status == 0);
    CHECK(HALSIM_GetQuadratureEncoderCount(encoder.index) == 0);
    packet[1] = 2;
    packet[8] = 50;
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK(HALSIM_GetQuadratureEncoderCount(encoder.index) == 8);
    HAL_ResetQuadratureEncoder(encoder.handle, &status);
    packet[1] = 3;
    packet[8] = 55;
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK(HALSIM_GetQuadratureEncoderCount(encoder.index) == 5);
  }
  {
    TestQuadratureEncoder unrelated{4, 6};
    packet[1] = 4;
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK(HALSIM_GetQuadratureEncoderCount(unrelated.index) == 0);
  }
  {
    TestQuadratureEncoder replacement{4, 5};
    packet[1] = 5;
    REQUIRE(xrp.HandleXRPUpdate(packet));
    CHECK(HALSIM_GetQuadratureEncoderCount(replacement.index) == 55);
  }
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP maps all four encoder channel pairs to HAL", "[xrp]") {
  XRP xrp;
  TestQuadratureEncoder encoder3{11, 10};
  TestQuadratureEncoder encoder2{8, 9};
  TestQuadratureEncoder encoder1{7, 6};
  TestQuadratureEncoder encoder0{4, 5};
  auto packet = MakeStatus(
      1,
      STATUS_QUADRATURE_ENCODER_0 | STATUS_QUADRATURE_ENCODER_1 |
          STATUS_QUADRATURE_ENCODER_2 | STATUS_QUADRATURE_ENCODER_3,
      {0,    0,    0,    10,   0xff, 0xff, 0xff, 0xff, 0,    0,    0,
       20,   0xff, 0xff, 0xff, 0xff, 0,    0,    0,    30,   0xff, 0xff,
       0xff, 0xff, 0,    0,    0,    40,   0xff, 0xff, 0xff, 0xff});
  REQUIRE(xrp.HandleXRPUpdate(packet));
  CHECK(HALSIM_GetQuadratureEncoderCount(encoder0.index) == 10);
  CHECK(HALSIM_GetQuadratureEncoderCount(encoder1.index) == 20);
  CHECK(HALSIM_GetQuadratureEncoderCount(encoder2.index) == 30);
  CHECK(HALSIM_GetQuadratureEncoderCount(encoder3.index) == 40);
}

TEST_CASE("XRP resolves a dynamic SPSM for each typed connection",
          "[xrp][bluetooth]") {
  for (auto type :
       {XRPBluetoothAddressType::PUBLIC, XRPBluetoothAddressType::RANDOM}) {
    auto config = HALSimXRPTest::Config(type);
    CHECK(config.address == "11:22:33:44:55:66");
    CHECK(config.addressType == type);
    CHECK(config.psm == 0);
    CHECK(config.preferL2CAP);
    CHECK(config.gattPsmCharacteristicUuid ==
          "7d2ea28d-f7bd-485d-9d6a-2c3f0b214a3f");
    CHECK(config.gattServiceUuid == XRP_GATT_SERVICE_UUID);
    CHECK(config.maxPacketSize == 512);
    CHECK(config.minReceivePacketSize == 92);
    CHECK_FALSE(config.pairOnConnect);
  }
}

TEST_CASE_METHOD(HALSimulationTest,
                 "Connect checks a previously selected XRP again",
                 "[xrp][scan]") {
  std::string target;
  auto type = XRPBluetoothAddressType::RANDOM;
  SECTION("Public Bluetooth address") {
    target = "11:22:33:44:55:AB";
    type = XRPBluetoothAddressType::PUBLIC;
  }
  SECTION("Random Bluetooth address") {
    target = "C1:22:33:44:55:AB";
  }
  SECTION("CoreBluetooth peripheral identifier") {
    target = "B2551E25-AD75-48AC-9730-C84D398E2061";
  }

  wpi::net::EventLoopRunner runner;
  XRPConnectionStatus pending, waiting, result;
  runner.ExecSync([&](auto& loop) {
    auto client = std::make_shared<HALSimXRP>(loop);
    // Skip Initialize to avoid opening the user's settings or a radio client.
    client->RememberBluetoothTarget(target, type, "Blue");
    client->ConnectBluetooth(target, type, "Blue");
    auto cancelled = HALSimXRPTest::AvailabilityId(*client);
    client->DisconnectBluetooth();
    client->ConnectBluetooth(target, type, "Blue");
    HALSimXRPTest::ExpireCheck(*client, cancelled);
    pending = client->GetConnectionStatus();
    // Complete on the loop before the queued radio scan can start.
    wpi::net::BluetoothLEDeviceScanResult scan;
    scan.supported = true;
    auto& device = scan.devices.emplace_back(target, "Blue", type);
    device.serviceData[XRP_GATT_SERVICE_UUID] = {1, 1, 2, 3, 4, 'L', 'a', 'b'};
    HALSimXRPTest::FinishStartupCheck(*client, scan);
    waiting = client->GetConnectionStatus();
    HALSimXRPTest::ExpireCheck(*client, HALSimXRPTest::AvailabilityId(*client));
    result = client->GetConnectionStatus();
  });
  CHECK(pending.checkingAvailability);
  CHECK(pending.connecting);
  CHECK(waiting.checkingAvailability);
  CHECK(waiting.status == "In use by Lab");
  CHECK_FALSE(result.connecting);
  CHECK(result.status == "In use by Lab");
  CHECK_FALSE(result.startupBusyData.empty());
}

TEST_CASE_METHOD(HALSimulationTest, "XRP handoff needs a live idle report",
                 "[xrp][scan]") {
  using namespace std::chrono_literals;
  const bool startup = GENERATE(false, true);
  CAPTURE(startup);
  constexpr auto ADDRESS = "11:22:33:44:55:AB";
  constexpr auto TYPE = XRPBluetoothAddressType::PUBLIC;
  wpi::net::BluetoothLEDeviceScanResult next;
  next.supported = true;
  auto& device = next.devices.emplace_back(ADDRESS, "Blue", TYPE);
  device.advertisementReceived = true;
  bool released = false;
  bool cancelled = false;
  bool retry = false;
  SECTION("Live idle target") {
    released = true;
  }
  SECTION("Retry after the owner left") {
    retry = true;
    released = true;
  }
  SECTION("Retry with only cached data") {
    retry = true;
    device.advertisementReceived = false;
  }
  SECTION("Cached target") {
    device.advertisementReceived = false;
  }
  SECTION("Different address type") {
    device.addressType = XRPBluetoothAddressType::RANDOM;
  }
  SECTION("A different XRP with the same name") {
    device.target = "11:22:33:44:55:AC";
  }
  SECTION("Invalid service data") {
    device.serviceData[XRP_GATT_SERVICE_UUID] = {2, 1, 2, 3, 4};
  }
  SECTION("Scan failed") {
    next.error = "Discovery failed";
  }
  SECTION("Disconnect while waiting") {
    cancelled = true;
  }
  SECTION("Another adapter still sees the owner") {
    auto& owner = next.devices.emplace_back(ADDRESS, "Blue", TYPE);
    owner.serviceData[XRP_GATT_SERVICE_UUID] = {1, 1, 2, 3, 4};
  }

  wpi::net::EventLoopRunner runner;
  XRPConnectionStatus waiting, result;
  std::chrono::milliseconds firstTimeout, handoffTimeout;
  runner.ExecSync([&](auto& loop) {
    auto client = std::make_shared<HALSimXRP>(loop);
    if (startup) {
      HALSimXRPTest::BeginStartupCheck(*client);
      client->Start();
    } else {
      client->ConnectBluetooth(ADDRESS, TYPE, "Blue");
    }
    firstTimeout = HALSimXRPTest::ScanTimeout(*client);
    wpi::net::BluetoothLEDeviceScanResult busy;
    auto& owner = busy.devices.emplace_back(ADDRESS, "Blue", TYPE);
    owner.serviceData[XRP_GATT_SERVICE_UUID] = {1, 1, 2, 3, 4};
    HALSimXRPTest::FinishStartupCheck(*client, busy);
    waiting = client->GetConnectionStatus();
    if (retry) {
      HALSimXRPTest::ExpireCheck(*client,
                                 HALSimXRPTest::AvailabilityId(*client));
      client->ConnectBluetooth(ADDRESS, TYPE, "Blue");
    }
    handoffTimeout = HALSimXRPTest::ScanTimeout(*client);
    if (cancelled) {
      client->DisconnectBluetooth();
    }
    HALSimXRPTest::FinishStartupCheck(*client, next);
    HALSimXRPTest::ExpireCheck(*client, HALSimXRPTest::AvailabilityId(*client));
    result = client->GetConnectionStatus();
  });
#ifdef _WIN32
  CHECK(firstTimeout == 12s);
#else
  CHECK(firstTimeout == 4s);
#endif
  CHECK(handoffTimeout > 0ms);
  CHECK(handoffTimeout <= 4s);
  CHECK(waiting.checkingAvailability);
  CHECK(waiting.status == "In use");
  CHECK_FALSE(result.checkingAvailability);
  CHECK(result.connecting == released);
  CHECK(result.startupBusyData.empty() == (released || cancelled));
  if (released) {
    CHECK(result.status == "Connecting");
    CHECK(result.error.empty());
  } else if (cancelled) {
    CHECK(result.status == "Disconnected by user");
  } else {
    CHECK(result.status == "In use");
  }
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP checks the saved target before connecting",
                 "[xrp][scan]") {
  wpi::net::EventLoopRunner runner;
  std::shared_ptr<HALSimXRP> client;
  runner.ExecSync([&](auto& loop) {
    client = std::make_shared<HALSimXRP>(loop);
    HALSimXRPTest::BeginStartupCheck(*client);
  });
  auto saved = client->GetConnectionStatus();
  wpi::net::BluetoothLEDeviceScanResult scan;
  scan.supported = true;
  auto& device = scan.devices.emplace_back(saved.targetAddress, "WPIXRP-Blue",
                                           saved.addressType);
  auto& data = device.serviceData[XRP_GATT_SERVICE_UUID];
  data = {1, 1, 2, 3, 4};
  auto finish = [&] {
    runner.ExecSync(
        [&](auto&) { HALSimXRPTest::FinishStartupCheck(*client, scan); });
    return client->GetConnectionStatus();
  };

  SECTION(
      "A busy report at the deadline stops auto-connect, even without a name") {
    device.name.clear();
    data.insert(data.end(), {'T', 'a', 'b', 'l', 'e', ' ', '0', '7'});
    auto status = finish();
    CHECK_FALSE(status.checkingAvailability);
    CHECK_FALSE(status.connecting);
    CHECK(status.status == "In use by Table 07");
    CHECK(status.error.find("Connect") != std::string::npos);
    CHECK(status.startupBusyData == data);
    CHECK(status.targetName == saved.targetName);
    scan.devices.clear();
    CHECK(finish().status == status.status);  // Late deadline.
    client->ClearStartupBusyWarning();
    status = client->GetConnectionStatus();
    CHECK(status.error.empty());
    CHECK(status.startupBusyData.empty());
    CHECK_FALSE(status.connecting);
  }

  SECTION("An anonymous connection is still busy") {
    auto status = finish();
    CHECK(status.status == "In use");
    CHECK_FALSE(status.connecting);
  }

  SECTION("A cached entry cannot hide a live report on a second adapter") {
    device.target = "11:22:33:44:55:ab";
    scan.devices.insert(
        scan.devices.begin(),
        {saved.targetAddress, "WPIXRP-Blue", saved.addressType});
    CHECK(finish().status == "In use");
  }

  SECTION("Disconnect cancels the check and keeps the saved target") {
    client->DisconnectBluetooth();
    scan.devices.clear();
    auto status = finish();
    CHECK_FALSE(status.checkingAvailability);
    CHECK_FALSE(status.connecting);
    CHECK(status.status == "Disconnected by user");
    CHECK(status.targetAddress == saved.targetAddress);
  }

  SECTION("Without a valid busy report the normal connection proceeds") {
    SECTION("Another device with the same name") {
      device.target = "AA:BB:CC:DD:EE:FF";
    }
    SECTION("Different address type") {
      device.addressType = XRPBluetoothAddressType::RANDOM;
    }
    SECTION("Invalid data") {
      data[0] = 2;
    }
    SECTION("Available or cached device") {
      device.serviceData.clear();
    }
    SECTION("Failed scan") {
      scan.error = "Discovery failed";
    }
    SECTION("No report before deadline") {
      scan.devices.clear();
    }
    auto status = finish();
    CHECK_FALSE(status.checkingAvailability);
    CHECK(status.connecting);
    CHECK(status.status == "Connecting");
    CHECK(status.error.empty());
    CHECK(status.startupBusyData.empty());
  }
}

TEST_CASE_METHOD(
    HALSimulationTest,
    "XRP command timeout is independent of robot cycles and packets", "[xrp]") {
  using namespace std::chrono_literals;
  wpi::net::EventLoopRunner runner;
  std::shared_ptr<HALSimXRP> client;
  std::future<bool> result;
  runner.ExecSync([&](auto& loop) {
    client = std::make_shared<HALSimXRP>(loop);
    auto deadline = std::chrono::steady_clock::now() + 20ms;
    result = HALSimXRPTest::AwaitIdentify(*client, deadline);
  });
  REQUIRE(result.wait_for(30s) == std::future_status::ready);
  CHECK_FALSE(result.get());
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP checks the command deadline before accepting an ACK",
                 "[xrp]") {
  using namespace std::chrono_literals;
  bool late = false;
  SECTION("On time") {}
  SECTION("Loop blocked past deadline") {
    late = true;
  }
  wpi::net::EventLoopRunner runner;
  std::future<bool> result;
  bool pending = false;
  bool completed = false;
  runner.ExecSync([&](auto& loop) {
    auto client = std::make_shared<HALSimXRP>(loop);
    result = HALSimXRPTest::AwaitIdentify(
        *client, std::chrono::steady_clock::now() + 1h);
    // Expire the deadline after arming so only the packet parser can reject
    // the late ACK before the loop gets a chance to run the timer.
    if (late) {
      HALSimXRPTest::ExpireCommandDeadline(*client);
    }
    pending = result.wait_for(0s) == std::future_status::timeout;
    client->ParsePacket(MakeStatus(1, STATUS_COMMAND_ACK,
                                   {0, 7, 0x40, 0, COMMAND_ACK_SUCCESS}));
    completed = result.wait_for(0s) == std::future_status::ready;
  });
  REQUIRE(pending);
  REQUIRE(completed);
  CHECK(result.get() == !late);
}

TEST_CASE_METHOD(HALSimulationTest,
                 "XRP sends HAL outputs on simulation periodic after",
                 "[xrp]") {
  wpi::net::EventLoopRunner runner;
  std::shared_ptr<HALSimXRP> xrp;
  runner.ExecSync([&](wpi::net::uv::Loop& loop) {
    xrp = std::make_shared<HALSimXRP>(loop);
    // Exercise HAL callbacks without creating a Bluetooth connection.
    xrp->Start();
    xrp->Start();
  });
  CHECK_FALSE(xrp->GetDataSnapshot().control.packet.present);
  std::promise<void> resume;
  std::promise<void> blocked;
  auto waiting = resume.get_future();
  runner.ExecAsync([&](auto&) {
    blocked.set_value();
    waiting.wait();
  });
  blocked.get_future().wait();
  SetSimOutput("XRPMotor:motorL", "throttle", 0.5);
  HALSIM_SetDriverStationDsAttached(true);
  HAL_SimPeriodicAfter();
  // The next robot cycle starts before the queued packet can be sent.
  HALSIM_SetDriverStationEnabled(true);
  SetSimOutput("XRPMotor:motorL", "throttle", 1.0);
  resume.set_value();
  std::promise<void> flushed;
  auto future = flushed.get_future();
  xrp->GetExec().Send([&] { flushed.set_value(); });
  future.get();
  auto snapshot = xrp->GetDataSnapshot();
  REQUIRE(snapshot.control.packet.present);
  CHECK(snapshot.control.packet.sequence == 0);
  CHECK_FALSE(snapshot.control.enabled);
  CHECK(snapshot.control.motors[0].value == 0.5f);

  runner.ExecSync([&](auto&) { HAL_SimPeriodicAfter(); });
  snapshot = xrp->GetDataSnapshot();
  CHECK(snapshot.control.packet.sequence == 1);
  // Without a transport the disabled write could not be submitted.
  CHECK_FALSE(snapshot.control.enabled);
  CHECK(snapshot.control.motors[0].value == 1.0f);

  runner.ExecSync([&](auto&) {
    HALSimXRPTest::SimulateDisabledSubmission(*xrp);
    HAL_SimPeriodicAfter();
  });
  snapshot = xrp->GetDataSnapshot();
  CHECK(snapshot.control.packet.sequence == 2);
  CHECK(snapshot.control.enabled);
  CHECK(snapshot.control.motors[0].value == 1.0f);

  std::weak_ptr<HALSimXRP> weakXrp = xrp;
  runner.ExecSync([&](wpi::net::uv::Loop&) { xrp.reset(); });
  CHECK(weakXrp.expired());
  // Destroying the client must remove its callback before the next cycle.
  HAL_SimPeriodicAfter();
}
