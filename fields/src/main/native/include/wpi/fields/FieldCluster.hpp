// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <map>
#include <vector>

#include "wpi/fields/FieldTag.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/protobuf/Protobuf.hpp"

namespace wpi::util {
class json;
}  // namespace wpi::util

namespace wpi::fields {

/**
 * A rigid group of tags that share a cluster pose.
 *
 * Tag poses are in field coordinates, like standalone FieldTags. Each tag's
 * offset from the cluster is derived from the cluster pose; see
 * GetTagOffsets().
 *
 * In JSON, a cluster is an entry in the "field-tags" array with "pose" and
 * "tags" keys.
 */
struct WPILIB_DLLEXPORT FieldCluster final {
  /// The cluster's pose in field coordinates.
  wpi::math::Pose3d pose;

  /// The cluster's tags, with poses in field coordinates. A Field rejects
  /// clusters with no tags.
  std::vector<FieldTag> tags;

  /**
   * Returns true if this cluster contains a tag with the given ID.
   *
   * @param ID The tag ID.
   * @return True if this cluster contains a tag with the given ID.
   */
  bool ContainsTag(int ID) const;

  /**
   * Returns the transform from the cluster pose to each tag, keyed by tag ID.
   *
   * @return The transform from the cluster pose to each tag.
   */
  std::map<int, wpi::math::Transform3d> GetTagOffsets() const;

  bool operator==(const FieldCluster&) const = default;
};

WPILIB_DLLEXPORT
void to_json(wpi::util::json& json, const FieldCluster& cluster);

WPILIB_DLLEXPORT
void from_json(const wpi::util::json& json, FieldCluster& cluster);

}  // namespace wpi::fields

#include "wpi/fields/proto/FieldClusterProto.hpp"
