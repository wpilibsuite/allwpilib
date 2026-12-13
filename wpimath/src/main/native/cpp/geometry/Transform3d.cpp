// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/geometry/Transform3d.hpp"

#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/util/json.hpp"

void wpi::math::to_json(wpi::util::json& json, const Transform3d& transform) {
  json.set_object();
  json["translation"] = transform.Translation();
  json["rotation"] = transform.Rotation();
}

void wpi::math::from_json(const wpi::util::json& json, Transform3d& transform) {
  transform = Transform3d{json.at("translation").get<Translation3d>(),
                          json.at("rotation").get<Rotation3d>()};
}
