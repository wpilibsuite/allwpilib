// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/util/Color8Bit.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/struct/Struct.hpp"

template <>
struct WPILIB_DLLEXPORT wpi::util::Struct<wpi::util::Color8Bit> final {
  static constexpr std::string_view GetTypeName() { return "Color8Bit"; }
  static constexpr size_t GetSize() { return 3; }
  static constexpr std::string_view GetSchema() {
    return "uint8 red;uint8 green;uint8 blue";
  }

  static wpi::util::Color8Bit Unpack(std::span<const uint8_t> data);
  static void Pack(std::span<uint8_t> data, const wpi::util::Color8Bit& value);
};

static_assert(wpi::util::StructSerializable<wpi::util::Color8Bit>);
