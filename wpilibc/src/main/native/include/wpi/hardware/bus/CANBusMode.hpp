// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi {

/**
 * The mode of a Systemcore CAN bus.
 */
enum class CANBusMode {
  /// Not reported yet.
  UNKNOWN = 0,
  /// Classic CAN at 1 Mbit/s.
  CLASSIC = 1,
  /// CAN FD at 1 Mbit/s with a 5 Mbit/s data phase.
  FD_5M = 2,
  /// A mode set outside of WPILib.
  OTHER = 3,
};

}  // namespace wpi
