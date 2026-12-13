// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "wpi/drivers/vision/limelight/LoadStatus.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::limelight {

/** .vpr pipeline override for Limelight::SetPipelineConfigurationOverride(). */
class WPILIB_DLLEXPORT PipelineConfiguration {
 public:
  /**
   * Wraps .vpr contents. Checks the
   * Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES size cap one time.
   *
   * @param contents The .vpr pipeline file contents
   * @return The wrapped configuration. Not valid when the contents are empty
   *         or too large
   */
  static PipelineConfiguration FromString(std::string_view contents);

  /**
   * Loads a .vpr file relative to the robot deploy directory (adds .vpr if
   * omitted).
   */
  static PipelineConfiguration FromDeployDirectory(
      std::string_view deployRelativePath);

  /** @return True if this holds a usable configuration */
  bool IsValid() const { return m_status == LoadStatus::OK; }

  /** @return Why this configuration is or is not usable */
  LoadStatus GetLoadStatus() const { return m_status; }

  /** @return The pipeline configuration file contents, or an empty string when
   * this instance is not valid. */
  std::string_view GetContents() const { return m_contents; }

  /** @return The configuration's size in bytes, or 0 when invalid */
  size_t GetSizeBytes() const { return m_contents.size(); }

 private:
  friend class Limelight;
  std::string m_contents;
  LoadStatus m_status = LoadStatus::NO_CONTENTS;
};

}  // namespace wpi::limelight
