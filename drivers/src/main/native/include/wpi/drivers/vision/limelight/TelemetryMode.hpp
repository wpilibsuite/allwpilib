// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi::limelight {

/** Controls where Limelight sends its automatic telemetry. */
enum class TelemetryMode {
  /** Disables all telemetry publishing and logging. */
  OFF,
  /** Writes telemetry directly to a WPILib DataLog without publishing over
   *  NetworkTables. */
  LOG_ONLY,
  /** Publishes telemetry over NetworkTables (which DataLogManager records
   *  automatically when started). */
  LOG_AND_BROADCAST
};

}  // namespace wpi::limelight
