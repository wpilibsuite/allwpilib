// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/fields/FieldCluster.hpp"

#include <utility>
#include <vector>

#include "wpi/util/json.hpp"

using namespace wpi::fields;

void wpi::fields::to_json(wpi::util::json& json, const FieldCluster& cluster) {
  json = wpi::util::json::object("pose", cluster.pose, "tags", cluster.tags);
}

void wpi::fields::from_json(const wpi::util::json& json,
                            FieldCluster& cluster) {
  cluster.pose = json.at("pose").get<wpi::math::Pose3d>();
  std::vector<FieldClusterTag> tags;
  for (auto&& jtag : json.at("tags").get_array()) {
    tags.emplace_back(jtag.get<FieldClusterTag>());
  }
  cluster.tags = std::move(tags);
}
