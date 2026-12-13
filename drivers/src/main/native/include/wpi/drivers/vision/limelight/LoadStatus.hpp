// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

namespace wpi::limelight {

/** Result of loading a wpi::limelight::PipelineConfiguration or
 *  wpi::limelight::FieldMap. */
enum class LoadStatus {
  /** Loaded and within the size cap */
  OK,
  /** No contents or no file name were given (empty) */
  NO_CONTENTS,
  /** The deploy-directory file could not be read */
  READ_FAILED,
  /** The contents exceed the size cap */
  TOO_LARGE
};

}  // namespace wpi::limelight
