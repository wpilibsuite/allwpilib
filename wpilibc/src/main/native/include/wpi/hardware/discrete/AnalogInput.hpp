// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include "wpi/hal/AnalogInput.h"
#include "wpi/telemetry/TelemetryLoggable.hpp"
#include "wpi/util/Handle.hpp"

namespace wpi {

/**
 * Analog input class.
 *
 * Reads the voltage on an analog input channel.
 */
class AnalogInput : public wpi::telemetry::TelemetryLoggable {
 public:
  /**
   * Construct an analog input.
   *
   * @param channel The SmartIO channel to use.
   */
  explicit AnalogInput(int channel);

  AnalogInput(AnalogInput&&) = default;
  AnalogInput& operator=(AnalogInput&&) = default;

  ~AnalogInput() override = default;

  /**
   * Get a scaled sample straight from this channel.
   *
   * The value is scaled to units of Volts.
   *
   * @return A scaled sample straight from this channel.
   * @Common This is one of the commonly used methods for this class
   */
  double GetVoltage() const;

  /**
   * Get the channel number.
   *
   * @return The channel number.
   */
  int GetChannel() const;

  /**
   * Indicates this input is used by a simulated device.
   *
   * @param device simulated device handle
   */
  void SetSimDevice(HAL_SimDeviceHandle device);

  void LogTo(wpi::telemetry::TelemetryTable& table) const override;

  std::string_view GetTelemetryType() const override;

 private:
  int m_channel;
  wpi::util::Handle<HAL_AnalogInputHandle, HAL_FreeAnalogInputPort> m_port;
};

}  // namespace wpi
