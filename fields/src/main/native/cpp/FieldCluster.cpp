// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/fields/FieldCluster.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

#include "wpi/util/json.hpp"

using namespace wpi::fields;

bool FieldCluster::ContainsTag(int ID) const {
  return std::ranges::any_of(
      tags, [ID](const FieldTag& tag) { return tag.ID == ID; });
}

std::map<int, wpi::math::Transform3d> FieldCluster::GetTagOffsets() const {
  std::map<int, wpi::math::Transform3d> offsets;
  for (const auto& tag : tags) {
    offsets.insert_or_assign(tag.ID, wpi::math::Transform3d{pose, tag.pose});
  }
  return offsets;
}

void wpi::fields::to_json(wpi::util::json& json, const FieldCluster& cluster) {
  json = wpi::util::json::object("pose", cluster.pose, "tags", cluster.tags);
}

void wpi::fields::from_json(const wpi::util::json& json,
                            FieldCluster& cluster) {
  cluster.pose = json.at("pose").get<wpi::math::Pose3d>();
  std::vector<FieldTag> tags;
  for (auto&& jtag : json.at("tags").get_array()) {
    if (jtag.contains("tags")) {
      throw std::invalid_argument("clusters cannot be nested");
    }
    if (!jtag.contains("ID")) {
      throw std::invalid_argument("cluster tag needs \"ID\"");
    }
    tags.emplace_back(jtag.get<FieldTag>());
  }
  if (tags.empty()) {
    throw std::invalid_argument("cluster \"tags\" cannot be empty");
  }
  cluster.tags = std::move(tags);
}
