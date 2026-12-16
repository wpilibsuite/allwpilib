// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/PipelineConfiguration.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

#include "detail/Loaders.hpp"

namespace wpi::limelight {

PipelineConfiguration PipelineConfiguration::FromString(
    std::string_view contents) {
  if (contents.empty()) {
    throw std::invalid_argument(
        "Pipeline configuration contents must not be empty");
  }
  if (contents.size() > detail::kMaxPipelineConfigurationOverrideBytes) {
    throw std::invalid_argument(
        "Pipeline configuration exceeds " +
        std::to_string(detail::kMaxPipelineConfigurationOverrideBytes) +
        " bytes");
  }
  return PipelineConfiguration{std::string{contents}};
}

PipelineConfiguration PipelineConfiguration::FromDeployDirectory(
    std::string_view deployRelativePath) {
  if (deployRelativePath.empty()) {
    throw std::invalid_argument(
        "Pipeline configuration path must not be empty");
  }
  return FromString(detail::ReadDeployFileForNT(
      deployRelativePath, ".vpr",
      detail::kMaxPipelineConfigurationOverrideBytes,
      "pipeline configuration"));
}

}  // namespace wpi::limelight
