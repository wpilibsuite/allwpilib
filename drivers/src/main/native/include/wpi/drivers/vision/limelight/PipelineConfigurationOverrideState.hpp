// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi::limelight {

/** Pipeline configuration override state reported by the camera. */
enum class PipelineConfigurationOverrideState {
  /** No override requested */
  OFF,
  /** The override is applied */
  ACTIVE,
  /** The camera web interface forced the override off */
  FORCED_OFF,
  /** The override is enabled but no configuration is published */
  NO_STRING,
  /** The published configuration failed to parse or was too large */
  PARSE_ERROR,
  /** The camera reported a state this library does not know */
  UNKNOWN
};

}  // namespace wpi::limelight
