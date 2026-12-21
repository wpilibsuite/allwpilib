// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/struct/Color8BitStruct.hpp"

using StructType = wpi::util::Struct<wpi::util::Color8Bit>;

wpi::util::Color8Bit StructType::Unpack(std::span<const uint8_t> data) {
  return wpi::util::Color8Bit{data[0], data[1], data[2]};
}

void StructType::Pack(std::span<uint8_t> data,
                      const wpi::util::Color8Bit& value) {
  data[0] = static_cast<uint8_t>(value.red);
  data[1] = static_cast<uint8_t>(value.green);
  data[2] = static_cast<uint8_t>(value.blue);
}
