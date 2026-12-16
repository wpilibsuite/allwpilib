// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

#include "wpi/util/SymbolExports.hpp"

namespace wpi::limelight {

/** .vpr pipeline override for Limelight::SetPipelineConfigurationOverride(). */
class WPILIB_DLLEXPORT PipelineConfiguration {
 public:
  /**
   * Wraps .vpr contents, validating against
   * Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES.
   *
   * @param contents The .vpr pipeline file contents.
   * @return The wrapped configuration.
   * @throws std::invalid_argument if contents is empty or exceeds
   *         Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES bytes.
   */
  static PipelineConfiguration FromString(std::string_view contents);

  /**
   * Loads a .vpr file relative to the robot deploy directory (adds .vpr if
   * omitted).
   *
   * @param deployRelativePath Relative path in the deploy directory.
   * @return Loaded pipeline configuration.
   * @throws std::invalid_argument if the path is empty or absolute, or the
   *         file is empty or exceeds
   *         Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES bytes.
   * @throws std::runtime_error if the file cannot be read.
   */
  static PipelineConfiguration FromDeployDirectory(
      std::string_view deployRelativePath);

  /** @return The pipeline configuration file contents. */
  std::string_view GetContents() const { return m_contents; }

  /** @return The configuration's size in bytes. */
  size_t GetSizeBytes() const { return m_contents.size(); }

 private:
  friend class Limelight;
  explicit PipelineConfiguration(std::string contents)
      : m_contents(std::move(contents)) {}
  std::string m_contents;
};

}  // namespace wpi::limelight
