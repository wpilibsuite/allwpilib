// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi::limelight {

/** Camera connection and frame health status. */
enum class Status {
  /** A decodable frame has been received within the stale threshold. */
  OK,
  /** No frame has been received yet. */
  NO_DATA,
  /** The newest frame is older than the stale threshold. */
  STALE,
  /** The newest frame failed to decode. See LimelightResults::error. */
  DECODE_ERROR
};

}  // namespace wpi::limelight
