// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::util {
class json;
}  // namespace wpi::util

namespace wpi::fields {

/**
 * Represents a field cluster tag's metadata.
 */
struct WPILIB_DLLEXPORT FieldClusterTag final {
  /// The tag's ID.
  int ID;

  /// The tag's pose relative to the cluster's pose.
  wpi::math::Pose3d pose;

  /**
   * Returns the transform from the cluster's pose to the tag's pose.
   *
   * @return The transform from the cluster's pose to the tag's pose.
   */
  wpi::math::Transform3d GetTransform() const {
    return wpi::math::Transform3d{pose.Translation(), pose.Rotation()};
  }

  bool operator==(const FieldClusterTag&) const = default;
};

WPILIB_DLLEXPORT
void to_json(wpi::util::json& json, const FieldClusterTag& tag);

WPILIB_DLLEXPORT
void from_json(const wpi::util::json& json, FieldClusterTag& tag);

}  // namespace wpi::fields
