// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** Controls where {@link Limelight} sends its automatic telemetry. */
public enum TelemetryMode {
  /** Disables all telemetry publishing and logging. */
  OFF,
  /**
   * Writes telemetry directly to a WPILib DataLog without publishing over NetworkTables. Does not
   * start {@code DataLogManager}; teams must call {@code DataLogManager.start()} or pass a {@code
   * DataLog} to {@link Limelight#withTelemetry(org.wpilib.datalog.DataLog)}.
   */
  LOG_ONLY,
  /**
   * Publishes telemetry over NetworkTables (which {@code DataLogManager} records automatically when
   * started).
   */
  LOG_AND_BROADCAST
}
