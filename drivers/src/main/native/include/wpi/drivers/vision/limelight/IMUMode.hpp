// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi::limelight {

/** IMU source for MegaTag2 robot yaw. */
enum class IMUMode {
  /** External orientation only. */
  EXTERNAL = 0,
  /** External orientation, seeding the internal IMU. */
  EXTERNAL_SEED_INTERNAL = 1,
  /** Internal IMU only. */
  INTERNAL = 2,
  /** Internal IMU with MegaTag1 complementary assist. */
  INTERNAL_MT1_ASSIST = 3,
  /** Internal IMU with external-orientation complementary assist. */
  INTERNAL_EXTERNAL_ASSIST = 4,
  /** Unrecognized mode reported by the camera. */
  UNKNOWN = -1
};

}  // namespace wpi::limelight
