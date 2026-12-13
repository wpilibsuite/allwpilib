// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/util/ct_string.hpp"
#include "wpi/util/struct/Struct.hpp"

template <int Rows, int Cols, int Options, int MaxRows, int MaxCols>
  requires(Cols != 1)
struct wpi::util::Struct<
    wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>> {
  static constexpr ct_string TYPE_NAME =
      wpi::util::Concat("Matrix__"_ct_string, wpi::util::NumToCtString<Rows>(),
                        "_"_ct_string, wpi::util::NumToCtString<Cols>());
  static constexpr std::string_view GetTypeName() { return TYPE_NAME; }
  static constexpr size_t GetSize() { return Rows * Cols * 8; }
  static constexpr ct_string SCHEMA =
      wpi::util::Concat("double data["_ct_string,
                        wpi::util::NumToCtString<Rows * Cols>(), "]"_ct_string);
  static constexpr std::string_view GetSchema() { return SCHEMA; }

  static wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols> Unpack(
      std::span<const uint8_t> data) {
    constexpr size_t DATA_OFF = 0;
    wpi::util::array<double, Rows * Cols> mat_data =
        wpi::util::UnpackStructArray<double, DATA_OFF, Rows * Cols>(data);
    wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols> mat;
    for (int row = 0; row < Rows; row++) {
      for (int col = 0; col < Cols; col++) {
        mat(row, col) = mat_data[row * Cols + col];
      }
    }
    return mat;
  }

  static void Pack(
      std::span<uint8_t> data,
      const wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>& value) {
    constexpr size_t DATA_OFF = 0;
    wpi::util::array<double, Rows * Cols> mat_data(wpi::util::empty_array);
    // The wire format is row-major regardless of Eigen's storage order.
    for (int row = 0; row < Rows; row++) {
      for (int col = 0; col < Cols; col++) {
        mat_data[row * Cols + col] = value(row, col);
      }
    }
    wpi::util::PackStructArray<DATA_OFF, Rows * Cols>(data, mat_data);
  }
};

static_assert(wpi::util::StructSerializable<wpi::math::Matrixd<1, 2>>);
static_assert(wpi::util::StructSerializable<wpi::math::Matrixd<3, 3>>);
