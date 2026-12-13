// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/FieldMap.hpp"

#include <string>
#include <string_view>

#include "detail/Loaders.hpp"

namespace wpi::limelight {

FieldMap FieldMap::FromString(std::string_view contents) {
  if (contents.empty()) {
    detail::WarnLoader("field map rejected: no contents");
    return FieldMap{};
  }
  if (contents.size() > detail::kMaxSharedMapBytes) {
    detail::WarnLoader("field map rejected: larger than " +
                       std::to_string(detail::kMaxSharedMapBytes) + " bytes");
    FieldMap bad;
    bad.m_status = LoadStatus::TOO_LARGE;
    return bad;
  }
  FieldMap map;
  map.m_contents = std::string{contents};
  map.m_status = LoadStatus::OK;
  return map;
}

FieldMap FieldMap::FromDeployDirectory(std::string_view deployRelativePath) {
  if (deployRelativePath.empty()) {
    detail::WarnLoader("no field map file name given");
    return FieldMap{};
  }
  detail::LoadedFile loaded = detail::ReadDeployFileForNT(
      deployRelativePath, ".fmap", detail::kMaxSharedMapBytes, "field map");
  if (loaded.status != LoadStatus::OK) {
    FieldMap bad;
    bad.m_status = loaded.status;
    return bad;
  }
  return FromString(loaded.contents);
}

}  // namespace wpi::limelight
