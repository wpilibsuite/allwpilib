// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/bus/SerialPort.hpp"

#include <string>

#include "wpi/hal/Errors.h"
#include "wpi/hal/SerialPort.h"
#include "wpi/system/Errors.hpp"
#include "wpi/util/UsageReporting.hpp"

using namespace wpi;

SerialPort::SerialPort(int baudRate, std::string_view portName, int dataBits,
                       SerialPort::Parity parity,
                       SerialPort::StopBits stopBits) {
  // Check arguments even when the device is absent or running in simulation.
  if (baudRate < 0) {
    throw WPILIB_MakeError(err::ParameterOutOfRange,
                           "baudRate must be nonnegative, got {}", baudRate);
  }
  if (dataBits < 5 || dataBits > 8) {
    throw WPILIB_MakeError(err::ParameterOutOfRange,
                           "dataBits must be between 5 and 8, got {}",
                           dataBits);
  }
  if (parity < Parity::NONE || parity > Parity::SPACE) {
    throw WPILIB_MakeError(err::ParameterOutOfRange, "Invalid parity value {}",
                           static_cast<int>(parity));
  }
  if (stopBits != StopBits::ONE && stopBits != StopBits::ONE_POINT_FIVE &&
      stopBits != StopBits::TWO) {
    throw WPILIB_MakeError(err::ParameterOutOfRange,
                           "Invalid stop bits value {}",
                           static_cast<int>(stopBits));
  }
  if ((stopBits == StopBits::ONE_POINT_FIVE && dataBits != 5) ||
      (stopBits == StopBits::TWO && dataBits == 5)) {
    throw WPILIB_MakeError(err::InvalidParameter,
                           "Invalid stop bits for {} data bits", dataBits);
  }

  int32_t status = 0;
  std::string portNameString{portName};

  try {
    m_portHandle = HAL_InitializeSerialPort(portNameString.c_str(), &status);
    WPILIB_CheckErrorStatus(status, "Port {}", portName);
    if (!IsOpen()) {
      return;
    }

    HAL_SetSerialBaudRate(m_portHandle, baudRate, &status);
    WPILIB_CheckErrorStatus(status, "SetSerialBaudRate {}", baudRate);
    HAL_SetSerialDataBits(m_portHandle, dataBits, &status);
    WPILIB_CheckErrorStatus(status, "SetSerialDataBits {}", dataBits);
    HAL_SetSerialParity(m_portHandle, static_cast<int32_t>(parity), &status);
    WPILIB_CheckErrorStatus(status, "SetSerialParity {}",
                            static_cast<int>(parity));
    HAL_SetSerialStopBits(m_portHandle, static_cast<int32_t>(stopBits),
                          &status);
    WPILIB_CheckErrorStatus(status, "SetSerialStopBits {}",
                            static_cast<int>(stopBits));

    // Set the default timeout to 5 seconds.
    SetTimeout(5_s);

    // Don't wait until the buffer is full to transmit.
    SetWriteBufferMode(WriteBufferMode::FLUSH_ON_ACCESS);

    DisableTermination();
  } catch (const RuntimeError& error) {
    if (error.code() != HAL_SERIAL_PORT_NOT_FOUND &&
        error.code() != HAL_SERIAL_PORT_OPEN_ERROR &&
        error.code() != HAL_SERIAL_PORT_ERROR) {
      throw;
    }
    m_portHandle = HAL_INVALID_HANDLE;
    error.Report();
    return;
  }

  wpi::util::ReportUsage("SerialPort[" + portNameString + "]", "");
}

void SerialPort::SetFlowControl(SerialPort::FlowControl flowControl) {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_SetSerialFlowControl(m_portHandle, static_cast<int32_t>(flowControl),
                           &status);
  WPILIB_CheckErrorStatus(status, "SetFlowControl {}",
                          static_cast<int>(flowControl));
}

void SerialPort::EnableTermination(char terminator) {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_EnableSerialTermination(m_portHandle, terminator, &status);
  WPILIB_CheckErrorStatus(status, "EnableTermination {}", terminator);
}

void SerialPort::DisableTermination() {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_DisableSerialTermination(m_portHandle, &status);
  WPILIB_CheckErrorStatus(status, "DisableTermination");
}

int SerialPort::GetBytesReceived() {
  if (!IsOpen()) {
    return 0;
  }
  int32_t status = 0;
  int retVal = HAL_GetSerialBytesReceived(m_portHandle, &status);
  WPILIB_CheckErrorStatus(status, "GetBytesReceived");
  return retVal;
}

int SerialPort::Read(char* buffer, int count) {
  if (!IsOpen()) {
    return 0;
  }
  int32_t status = 0;
  int retVal = HAL_ReadSerial(m_portHandle, buffer, count, &status);
  WPILIB_CheckErrorStatus(status, "Read");
  return retVal;
}

int SerialPort::Write(const char* buffer, int count) {
  return Write(std::string_view(buffer, static_cast<size_t>(count)));
}

int SerialPort::Write(std::string_view buffer) {
  if (!IsOpen()) {
    return 0;
  }
  int32_t status = 0;
  int retVal =
      HAL_WriteSerial(m_portHandle, buffer.data(), buffer.size(), &status);
  WPILIB_CheckErrorStatus(status, "Write");
  return retVal;
}

void SerialPort::SetTimeout(wpi::units::second_t timeout) {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_SetSerialTimeout(m_portHandle, timeout.value(), &status);
  WPILIB_CheckErrorStatus(status, "SetTimeout");
}

void SerialPort::SetReadBufferSize(int size) {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_SetSerialReadBufferSize(m_portHandle, size, &status);
  WPILIB_CheckErrorStatus(status, "SetReadBufferSize {}", size);
}

void SerialPort::SetWriteBufferSize(int size) {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_SetSerialWriteBufferSize(m_portHandle, size, &status);
  WPILIB_CheckErrorStatus(status, "SetWriteBufferSize {}", size);
}

void SerialPort::SetWriteBufferMode(SerialPort::WriteBufferMode mode) {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_SetSerialWriteMode(m_portHandle, static_cast<int32_t>(mode), &status);
  WPILIB_CheckErrorStatus(status, "SetWriteBufferMode {}",
                          static_cast<int>(mode));
}

void SerialPort::Flush() {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_FlushSerial(m_portHandle, &status);
  WPILIB_CheckErrorStatus(status, "Flush");
}

void SerialPort::Reset() {
  if (!IsOpen()) {
    return;
  }
  int32_t status = 0;
  HAL_ClearSerial(m_portHandle, &status);
  WPILIB_CheckErrorStatus(status, "Reset");
}
