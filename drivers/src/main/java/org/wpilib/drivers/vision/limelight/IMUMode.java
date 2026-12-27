// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** IMU source for MegaTag2 robot yaw. */
public enum IMUMode {
  /** External orientation only. */
  EXTERNAL(0),
  /** External orientation, seeding the internal IMU. */
  EXTERNAL_SEED_INTERNAL(1),
  /** Internal IMU only. */
  INTERNAL(2),
  /** Internal IMU with MegaTag1 complementary assist. */
  INTERNAL_MT1_ASSIST(3),
  /** Internal IMU with external-orientation complementary assist. */
  INTERNAL_EXTERNAL_ASSIST(4),
  /** Unrecognized mode reported by the camera. */
  UNKNOWN(-1);

  final int ntValue;

  IMUMode(int ntValue) {
    this.ntValue = ntValue;
  }

  static IMUMode fromNtValue(int value) {
    return switch (value) {
      case 0 -> EXTERNAL;
      case 1 -> EXTERNAL_SEED_INTERNAL;
      case 2 -> INTERNAL;
      case 3 -> INTERNAL_MT1_ASSIST;
      case 4 -> INTERNAL_EXTERNAL_ASSIST;
      default -> UNKNOWN;
    };
  }
}
