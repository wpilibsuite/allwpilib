// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/struct/ColorStruct.hpp"

namespace {
constexpr size_t RED_OFF = 0;
constexpr size_t GREEN_OFF = RED_OFF + 8;
constexpr size_t BLUE_OFF = GREEN_OFF + 8;
}  // namespace

using StructType = wpi::util::Struct<wpi::util::Color>;

wpi::util::Color StructType::Unpack(std::span<const uint8_t> data) {
  wpi::util::Color color;
  color.red = wpi::util::UnpackStruct<double, RED_OFF>(data);
  color.green = wpi::util::UnpackStruct<double, GREEN_OFF>(data);
  color.blue = wpi::util::UnpackStruct<double, BLUE_OFF>(data);
  return color;
}

void StructType::Pack(std::span<uint8_t> data, const wpi::util::Color& value) {
  wpi::util::PackStruct<RED_OFF>(data, value.red);
  wpi::util::PackStruct<GREEN_OFF>(data, value.green);
  wpi::util::PackStruct<BLUE_OFF>(data, value.blue);
}
