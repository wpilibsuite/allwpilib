// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/halsim/xrp/XRP.hpp"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>
#include <vector>

#include "wpi/hal/Ports.h"
#include "wpi/hal/SimDevice.h"
#include "wpi/hal/simulation/AnalogInData.h"
#include "wpi/hal/simulation/DIOData.h"
#include "wpi/hal/simulation/DriverStationData.h"
#include "wpi/hal/simulation/IMUData.h"
#include "wpi/hal/simulation/QuadratureEncoderData.h"
#include "wpi/hal/simulation/SimDeviceData.h"
#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/util/Endian.hpp"

using namespace wpilibxrp;

namespace {

bool RobotEnabled() {
  return HALSIM_GetDriverStationDsAttached() &&
         HALSIM_GetDriverStationEnabled() && !HALSIM_GetDriverStationEStop();
}

bool HasField(uint16_t mask, uint16_t field) {
  return (mask & field) != 0;
}

size_t ExpectedStatusPayloadSize(uint16_t mask) {
  size_t size = 0;

  for (int encoder = 0; encoder < 4; encoder++) {
    if (HasField(mask, STATUS_QUADRATURE_ENCODER_0 << encoder)) {
      size += 8;
    }
  }

  if (HasField(mask, STATUS_DIO)) {
    size += 2;
  }
  if (HasField(mask, STATUS_GYRO)) {
    size += 24;
  }
  if (HasField(mask, STATUS_ACCEL)) {
    size += 12;
  }
  for (int analog = 0; analog < 3; analog++) {
    if (HasField(mask, STATUS_ANALOG_0 << analog)) {
      size += 2;
    }
  }
  if (HasField(mask, STATUS_INPUT_VOLTAGE)) {
    size += 2;
  }
  if (HasField(mask, STATUS_TIMING)) {
    size += 4;
  }
  if (HasField(mask, STATUS_COMMAND_ACK)) {
    size += 5;
  }

  return size;
}

void WriteUint16(wpi::net::raw_uv_ostream& buf, uint16_t value) {
  uint8_t bytes[2];
  wpi::util::support::endian::write16be(bytes, value);
  buf << bytes[0] << bytes[1];
}

void WriteInt16(wpi::net::raw_uv_ostream& buf, int16_t value) {
  WriteUint16(buf, static_cast<uint16_t>(value));
}

uint16_t ReadUint16(std::span<const uint8_t> packet, size_t offset = 0) {
  return wpi::util::support::endian::read16be(&packet[offset]);
}

float ReadFloat(std::span<const uint8_t> packet, size_t offset = 0) {
  return std::bit_cast<float>(
      wpi::util::support::endian::read32be(&packet[offset]));
}

int16_t EncodeMotorOutput(float value) {
  if (!std::isfinite(value)) {
    return 0;
  }
  return static_cast<int16_t>(std::clamp(value, -1.0f, 1.0f) * MOTOR_MAX_PWM);
}

uint8_t EncodeServoOutput(float value) {
  if (!std::isfinite(value)) {
    return 0;
  }
  return static_cast<uint8_t>(
      std::round(std::clamp(value, 0.0f, 1.0f) * SERVO_MAX_DEGREES));
}

float GetSimDouble(const char* deviceName, const char* valueName,
                   float defaultValue) {
  auto device = HALSIM_GetSimDeviceHandle(deviceName);
  auto value = HALSIM_GetSimValueHandle(device, valueName);
  return value ? HAL_GetSimValueDouble(value) : defaultValue;
}

}  // namespace

XRP::XRP()
    : m_encoders{std::make_unique<QuadratureEncoderSimData[]>(
          HAL_GetNumQuadratureEncoders())} {
  for (int i = 0; i < HAL_GetNumQuadratureEncoders(); ++i) {
    auto& encoder = m_encoders[i];
    encoder.index = i;
    encoder.initializedCallback =
        HALSIM_RegisterQuadratureEncoderInitializedCallback(
            i,
            [](const char*, void* param, const HAL_Value*) {
              static_cast<QuadratureEncoderSimData*>(param)->countOffset = 0;
            },
            &encoder, false);
    encoder.resetCallback = HALSIM_RegisterQuadratureEncoderResetCallback(
        i,
        [](const char*, void* param, const HAL_Value* value) {
          if (value->data.v_boolean) {
            auto& encoder = *static_cast<QuadratureEncoderSimData*>(param);
            // HAL calls this before zeroing the simulated encoder count.
            encoder.countOffset.fetch_add(
                HALSIM_GetQuadratureEncoderCount(encoder.index));
          }
        },
        &encoder, false);
  }
}

XRP::~XRP() {
  for (int i = 0; i < HAL_GetNumQuadratureEncoders(); ++i) {
    HALSIM_CancelQuadratureEncoderInitializedCallback(
        i, m_encoders[i].initializedCallback);
    HALSIM_CancelQuadratureEncoderResetCallback(i, m_encoders[i].resetCallback);
  }
}

bool XRP::HandleXRPUpdate(std::span<const uint8_t> packet) {
  if (packet.size() < PACKET_HEADER_SIZE) {
    return false;
  }

  uint16_t seq = (packet[0] << 8) + packet[1];
  uint16_t fieldMask = ReadUint16(packet, 3);
  if ((fieldMask & ~STATUS_ALL_FIELDS) != 0 ||
      packet.size() !=
          PACKET_HEADER_SIZE + ExpectedStatusPayloadSize(fieldMask)) {
    return false;
  }

  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    uint16_t distance = static_cast<uint16_t>(seq - m_wpilib_bound_seq);
    // Firmware may coalesce packets across rollover. Half the sequence space
    // or more is ambiguous and must be treated as stale.
    if (m_have_wpilib_bound_seq && (distance == 0 || distance >= 0x8000)) {
      return false;
    }

    m_wpilib_bound_seq = seq;
    m_have_wpilib_bound_seq = true;
    auto& packetInfo = m_data_snapshot.status.packet;
    packetInfo.present = true;
    packetInfo.sequence = seq;
    packetInfo.fieldMask = fieldMask;
    packetInfo.lastUpdate = std::chrono::steady_clock::now();
  }

  packet = packet.subspan(PACKET_HEADER_SIZE);
  for (int encoder = 0; encoder < 4; encoder++) {
    if (HasField(fieldMask, STATUS_QUADRATURE_ENCODER_0 << encoder)) {
      ReadQuadratureEncoderData(encoder, packet.subspan(0, 8));
      packet = packet.subspan(8);
    }
  }

  if (HasField(fieldMask, STATUS_DIO)) {
    ReadDIOData(packet[0], packet[1]);
    packet = packet.subspan(2);
  }

  if (HasField(fieldMask, STATUS_GYRO)) {
    ReadGyroData(packet.subspan(0, 24));
    packet = packet.subspan(24);
  }

  if (HasField(fieldMask, STATUS_ACCEL)) {
    ReadAccelData(packet.subspan(0, 12));
    packet = packet.subspan(12);
  }

  for (int analog = 0; analog < 3; analog++) {
    if (HasField(fieldMask, STATUS_ANALOG_0 << analog)) {
      ReadAnalogData(analog, packet.subspan(0, 2));
      packet = packet.subspan(2);
    }
  }

  if (HasField(fieldMask, STATUS_INPUT_VOLTAGE)) {
    ReadInputVoltageData(packet.subspan(0, 2));
    packet = packet.subspan(2);
  }

  if (HasField(fieldMask, STATUS_TIMING)) {
    packet = packet.subspan(4);
  }

  if (HasField(fieldMask, STATUS_COMMAND_ACK)) {
    ReadCommandAckData(packet.subspan(0, 5));
  }

  return true;
}

void XRP::SetupXRPSendBuffer(wpi::net::raw_uv_ostream& buf,
                             XRPControlData control) {
  // A disable received while this cycle waited on the loop takes precedence.
  control.enabled = control.enabled && RobotEnabled();
  control.packet.sequence = m_xrp_bound_seq;
  SetupSendHeader(buf, control.packet.fieldMask, control.enabled);
  for (const auto& motor : control.motors) {
    WriteInt16(buf, EncodeMotorOutput(motor.value));
  }
  for (const auto& servo : control.servos) {
    if (servo.present) {
      buf << EncodeServoOutput(servo.value);
    }
  }
  if (HasField(control.packet.fieldMask, CONTROL_DIO)) {
    uint8_t presentMask = 0;
    uint8_t valueMask = 0;
    for (size_t i = 0; i < control.digitalOutputs.size(); ++i) {
      const auto& output = control.digitalOutputs[i];
      if (output.present) {
        presentMask |= 1u << i;
        valueMask |= output.value ? 1u << i : 0u;
      }
    }
    buf << presentMask << valueMask;
  }
  ++m_xrp_bound_seq;
  std::scoped_lock lock(m_data_snapshot_mutex);
  m_data_snapshot.control = control;
}

uint16_t XRP::SetupRenameDeviceBuffer(wpi::net::raw_uv_ostream& buf,
                                      std::string_view deviceName) {
  uint16_t seq = m_xrp_bound_seq;
  SetupSendHeader(buf, CONTROL_DEVICE_NAME, RobotEnabled());
  buf << static_cast<uint8_t>(deviceName.size());
  for (char c : deviceName) {
    buf << static_cast<uint8_t>(c);
  }
  m_xrp_bound_seq++;
  return seq;
}

std::vector<uint8_t> XRP::MakeClientLabelPacket(std::string_view label) {
  if (!IsValidClientLabel(label)) {
    return {};
  }
  uint16_t seq = m_xrp_bound_seq++;
  std::vector<uint8_t> packet{static_cast<uint8_t>(seq >> 8),
                              static_cast<uint8_t>(seq),
                              0,
                              static_cast<uint8_t>(CONTROL_CLIENT_LABEL >> 8),
                              static_cast<uint8_t>(CONTROL_CLIENT_LABEL),
                              static_cast<uint8_t>(label.size())};
  packet.insert(packet.end(), label.begin(), label.end());
  return packet;
}

uint16_t XRP::SetupIdentifyBuffer(wpi::net::raw_uv_ostream& buf) {
  uint16_t seq = m_xrp_bound_seq;
  SetupSendHeader(buf, CONTROL_IDENTIFY, RobotEnabled());
  m_xrp_bound_seq++;
  return seq;
}

void XRP::ResetStatusPacketSequence() {
  std::scoped_lock lock(m_data_snapshot_mutex);
  m_have_wpilib_bound_seq = false;
  m_wpilib_bound_seq = 0;
}

XRPDataSnapshot XRP::GetDataSnapshot() const {
  std::scoped_lock lock(m_data_snapshot_mutex);
  return m_data_snapshot;
}

XRPControlData XRP::ReadHALOutputs() {
  constexpr std::array MOTOR_NAMES{"XRPMotor:motorL", "XRPMotor:motorR",
                                   "XRPMotor:motor3", "XRPMotor:motor4"};
  constexpr std::array SERVO_NAMES{"XRPServo:servo1", "XRPServo:servo2",
                                   "XRPServo:servo3", "XRPServo:servo4"};
  XRPControlData control;
  auto now = std::chrono::steady_clock::now();
  control.packet.present = true;
  control.packet.lastUpdate = now;
  control.enabled = RobotEnabled();
  for (int channel = 0; channel < 4; ++channel) {
    control.motors[channel] = {
        GetSimDouble(MOTOR_NAMES[channel], "throttle", 0.0f), true, now};
    control.packet.fieldMask |= CONTROL_MOTOR_0 << channel;
    // Keep the two onboard servos neutral even if the robot hasn't allocated
    // them.
    if (channel < 2 || HALSIM_GetSimDeviceHandle(SERVO_NAMES[channel])) {
      control.servos[channel] = {
          GetSimDouble(SERVO_NAMES[channel], "position", 0.5f), true, now};
      control.packet.fieldMask |= CONTROL_SERVO_4 << channel;
    }
  }
  for (int channel = 0; channel < 8; ++channel) {
    if (HALSIM_GetDIOInitialized(channel) && !HALSIM_GetDIOIsInput(channel)) {
      control.digitalOutputs[channel] = {HALSIM_GetDIOValue(channel) != 0, true,
                                         now};
      control.packet.fieldMask |= CONTROL_DIO;
    }
  }
  return control;
}

void XRP::SetupSendHeader(wpi::net::raw_uv_ostream& buf, uint16_t fieldMask,
                          bool enabled) {
  WriteUint16(buf, m_xrp_bound_seq);
  buf << static_cast<uint8_t>(enabled);
  WriteUint16(buf, fieldMask);
}

void XRP::ReadGyroData(std::span<const uint8_t> packet) {
  if (packet.size() < 24) {
    return;
  }

  float rate_x = ReadFloat(packet, 0);
  float rate_y = ReadFloat(packet, 4);
  float rate_z = ReadFloat(packet, 8);
  float angle_x = ReadFloat(packet, 12);
  float angle_y = ReadFloat(packet, 16);
  float angle_z = ReadFloat(packet, 20);

  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    auto& gyro = m_data_snapshot.status.gyro;
    gyro.value = {{rate_x, rate_y, rate_z}, {angle_x, angle_y, angle_z}};
    gyro.present = true;
    gyro.lastUpdate = std::chrono::steady_clock::now();
  }

  constexpr double DEGREES_TO_RADIANS = std::numbers::pi / 180.0;
  HALSIM_SetIMUGyroRateX(rate_x * DEGREES_TO_RADIANS);
  HALSIM_SetIMUGyroRateY(rate_y * DEGREES_TO_RADIANS);
  HALSIM_SetIMUGyroRateZ(rate_z * DEGREES_TO_RADIANS);
  HALSIM_SetIMUAngleX(angle_x * DEGREES_TO_RADIANS);
  HALSIM_SetIMUAngleY(angle_y * DEGREES_TO_RADIANS);
  HALSIM_SetIMUAngleZ(angle_z * DEGREES_TO_RADIANS);
  HALSIM_SetIMUYaw(angle_z * DEGREES_TO_RADIANS);
}

void XRP::ReadAccelData(std::span<const uint8_t> packet) {
  if (packet.size() < 12) {
    return;
  }

  float accel_x = ReadFloat(packet, 0);
  float accel_y = ReadFloat(packet, 4);
  float accel_z = ReadFloat(packet, 8);
  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    auto& accel = m_data_snapshot.status.accel;
    accel.value = {accel_x, accel_y, accel_z};
    accel.present = true;
    accel.lastUpdate = std::chrono::steady_clock::now();
  }

  constexpr double STANDARD_GRAVITY = 9.80665;
  HALSIM_SetIMUAccelX(accel_x * STANDARD_GRAVITY);
  HALSIM_SetIMUAccelY(accel_y * STANDARD_GRAVITY);
  HALSIM_SetIMUAccelZ(accel_z * STANDARD_GRAVITY);
}

void XRP::ReadDIOData(uint8_t presentMask, uint8_t valueMask) {
  auto now = std::chrono::steady_clock::now();
  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    for (int channel = 0; channel < 8; channel++) {
      uint8_t bit = 1u << channel;
      if ((presentMask & bit) == 0) {
        continue;
      }
      auto& digitalInput = m_data_snapshot.status.digitalInputs[channel];
      digitalInput.value = (valueMask & bit) != 0;
      digitalInput.present = true;
      digitalInput.lastUpdate = now;
    }
  }

  for (int channel = 0; channel < 8; channel++) {
    uint8_t bit = 1u << channel;
    if ((presentMask & bit) == 0) {
      continue;
    }
    if (HALSIM_GetDIOInitialized(channel) && HALSIM_GetDIOIsInput(channel)) {
      HALSIM_SetDIOValue(channel, (valueMask & bit) != 0);
    }
  }
}

void XRP::ReadQuadratureEncoderData(uint8_t encoderId,
                                    std::span<const uint8_t> packet) {
  if (packet.size() < 8) {
    return;
  }

  int32_t count =
      static_cast<int32_t>(wpi::util::support::endian::read32be(&packet[0]));
  uint32_t period_numerator =
      static_cast<uint32_t>(wpi::util::support::endian::read32be(&packet[4]));
  XRPQuadratureEncoderData encoderData;
  encoderData.count = count;
  if ((period_numerator >> 1) != 0 &&
      period_numerator != (std::numeric_limits<uint32_t>::max)()) {
    encoderData.period = static_cast<double>(period_numerator >> 1) /
                         QUADRATURE_ENCODER_PERIOD_DENOMINATOR;

    // If direction is not forward, return negative value for period.
    if (!(period_numerator & 1)) {
      encoderData.period = -encoderData.period;
    }
    encoderData.periodValid = true;
  }

  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    auto& encoder = m_data_snapshot.status.encoders[encoderId];
    encoder.value = encoderData;
    encoder.present = true;
    encoder.lastUpdate = std::chrono::steady_clock::now();
  }

  int channelA = 4 + 2 * encoderId;
  int channelB = channelA + 1;
  int index = HALSIM_FindQuadratureEncoderForChannel(channelA);
  if (index < 0) {
    return;
  }
  int a = HALSIM_GetQuadratureEncoderDigitalChannelA(index);
  int b = HALSIM_GetQuadratureEncoderDigitalChannelB(index);
  if (!((a == channelA && b == channelB) || (a == channelB && b == channelA))) {
    return;
  }

  auto offset = m_encoders[index].countOffset.load();
  HALSIM_SetQuadratureEncoderCount(
      index, static_cast<int32_t>(static_cast<uint32_t>(count) -
                                  static_cast<uint32_t>(offset)));
  if (encoderData.periodValid) {
    HALSIM_SetQuadratureEncoderDirection(index, encoderData.period > 0);
    HALSIM_SetQuadratureEncoderRate(
        index, HALSIM_GetQuadratureEncoderDistancePerPulse(index) /
                   encoderData.period);
  } else {
    HALSIM_SetQuadratureEncoderRate(index, 0.0);
  }
}

void XRP::ReadAnalogData(uint8_t analogId, std::span<const uint8_t> packet) {
  if (packet.size() < 2) {
    return;
  }

  float voltage = static_cast<float>(ReadUint16(packet)) * ANALOG_MAX_VOLTAGE /
                  ANALOG_MAX_VALUE;

  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    auto& analogInput = m_data_snapshot.status.analogInputs[analogId];
    analogInput.value = voltage;
    analogInput.present = true;
    analogInput.lastUpdate = std::chrono::steady_clock::now();
  }

  HALSIM_SetAnalogInVoltage(analogId, voltage);
}

void XRP::ReadInputVoltageData(std::span<const uint8_t> packet) {
  if (packet.size() < 2) {
    return;
  }

  float voltage = static_cast<float>(ReadUint16(packet)) /
                  INPUT_VOLTAGE_MILLIVOLTS_PER_VOLT;
  {
    std::scoped_lock lock(m_data_snapshot_mutex);
    auto& inputVoltage = m_data_snapshot.status.inputVoltage;
    inputVoltage.value = voltage;
    inputVoltage.present = true;
    inputVoltage.lastUpdate = std::chrono::steady_clock::now();
  }

  HALSIM_SetSystemcoreVInVoltage(voltage);
}

void XRP::ReadCommandAckData(std::span<const uint8_t> packet) {
  if (packet.size() < 5) {
    return;
  }

  std::scoped_lock lock(m_data_snapshot_mutex);
  auto& commandAck = m_data_snapshot.status.commandAck;
  commandAck.value.controlSeq = ReadUint16(packet, 0);
  commandAck.value.controlFieldMask = ReadUint16(packet, 2);
  commandAck.value.result = packet[4];
  commandAck.present = true;
  commandAck.lastUpdate = std::chrono::steady_clock::now();
}
