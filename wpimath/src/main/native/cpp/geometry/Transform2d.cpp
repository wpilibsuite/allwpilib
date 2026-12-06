// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/geometry/Transform2d.hpp"

#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/geometry/Translation2d.hpp"
#include "wpi/util/json.hpp"

void wpi::math::to_json(wpi::util::json& json, const Transform2d& transform) {
  json.set_object();
  json["translation"] = transform.Translation();
  json["rotation"] = transform.Rotation();
}

void wpi::math::from_json(const wpi::util::json& json, Transform2d& transform) {
  transform = Transform2d{json.at("translation").get<Translation2d>(),
                          json.at("rotation").get<Rotation2d>()};
}
