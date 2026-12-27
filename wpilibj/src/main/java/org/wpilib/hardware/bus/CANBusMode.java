// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.bus;

import org.wpilib.hardware.hal.can.CANJNI;

/** The mode of a Systemcore CAN bus. */
public enum CANBusMode {
  /** Not reported yet. */
  UNKNOWN(CANJNI.CAN_BUS_MODE_UNKNOWN),
  /** Classic CAN at 1 Mbit/s. */
  CLASSIC(CANJNI.CAN_BUS_MODE_CLASSIC),
  /** CAN FD at 1 Mbit/s with a 5 Mbit/s data phase. */
  FD_5M(CANJNI.CAN_BUS_MODE_FD_5M),
  /** A mode set outside of WPILib. */
  OTHER(CANJNI.CAN_BUS_MODE_OTHER);

  /** The native value. */
  public final int value;

  CANBusMode(int value) {
    this.value = value;
  }

  /**
   * Gets a mode from its native value.
   *
   * @param value native value
   * @return mode
   */
  public static CANBusMode fromValue(int value) {
    return switch (value) {
      case CANJNI.CAN_BUS_MODE_CLASSIC -> CLASSIC;
      case CANJNI.CAN_BUS_MODE_FD_5M -> FD_5M;
      case CANJNI.CAN_BUS_MODE_OTHER -> OTHER;
      default -> UNKNOWN;
    };
  }
}
