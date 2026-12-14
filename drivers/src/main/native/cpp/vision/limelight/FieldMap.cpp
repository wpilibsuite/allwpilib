// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/FieldMap.hpp"

#include <stdexcept>
#include <string>
#include <string_view>

#include "detail/Loaders.hpp"

namespace wpi::limelight {

FieldMap FieldMap::FromString(std::string_view contents) {
  if (contents.empty()) {
    throw std::invalid_argument("Field map contents must not be empty");
  }
  if (contents.size() > detail::kMaxSharedMapBytes) {
    throw std::invalid_argument("Field map exceeds " +
                                std::to_string(detail::kMaxSharedMapBytes) +
                                " bytes");
  }
  return FieldMap{std::string{contents}};
}

FieldMap FieldMap::FromDeployDirectory(std::string_view deployRelativePath) {
  if (deployRelativePath.empty()) {
    throw std::invalid_argument("Field map path must not be empty");
  }
  return FromString(detail::ReadDeployFileForNT(
      deployRelativePath, ".fmap", detail::kMaxSharedMapBytes, "field map"));
}

}  // namespace wpi::limelight
