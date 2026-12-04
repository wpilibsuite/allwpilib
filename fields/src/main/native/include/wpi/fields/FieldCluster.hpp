// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <vector>

#include "wpi/fields/FieldClusterTag.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::util {
class json;
}  // namespace wpi::util

namespace wpi::fields {

/**
 * Represents a field tag cluster's metadata.
 */
struct WPILIB_DLLEXPORT FieldCluster final {
  /// The cluster's pose.
  wpi::math::Pose3d pose;

  /// The cluster's tags, with poses relative to the cluster's pose.
  std::vector<FieldClusterTag> tags;

  bool operator==(const FieldCluster&) const = default;
};

WPILIB_DLLEXPORT
void to_json(wpi::util::json& json, const FieldCluster& cluster);

WPILIB_DLLEXPORT
void from_json(const wpi::util::json& json, FieldCluster& cluster);

}  // namespace wpi::fields
