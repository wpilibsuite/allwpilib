// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdexcept>

#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/math/protobuf/wpimath.npb.h"
#include "wpi/util/protobuf/Protobuf.hpp"
#include "wpi/util/protobuf/ProtobufCallbacks.hpp"

template <int Rows, int Cols, int Options, int MaxRows, int MaxCols>
  requires(Cols != 1)
struct wpi::util::Protobuf<
    wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>> {
  using MessageStruct = wpi_proto_ProtobufMatrix;
  using InputStream = wpi::util::ProtoInputStream<
      wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>>;
  using OutputStream = wpi::util::ProtoOutputStream<
      wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>>;

  static std::optional<
      wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>>
  Unpack(InputStream& stream) {
    constexpr bool isSmall = Rows * Cols * sizeof(double) < 256;
    using UnpackType = std::conditional_t<
        isSmall, wpi::util::UnpackCallback<double, Rows * Cols>,
        wpi::util::StdVectorUnpackCallback<double, Rows * Cols>>;
    UnpackType data;
    data.Vec().reserve(Rows * Cols);
    data.SetLimits(wpi::util::DecodeLimits::Fail);
    wpi_proto_ProtobufMatrix msg;
    msg.data = data.Callback();
    if (!stream.Decode(msg)) {
      return {};
    }

    if (msg.num_rows != Rows || msg.num_cols != Cols) {
      return {};
    }

    auto items = data.Items();

    if (items.size() != Rows * Cols) {
      return {};
    }

    wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols> mat;
    for (int row = 0; row < Rows; row++) {
      for (int col = 0; col < Cols; col++) {
        mat(row, col) = items[row * Cols + col];
      }
    }

    return mat;
  }

  static bool Pack(
      OutputStream& stream,
      const wpi::math::Matrixd<Rows, Cols, Options, MaxRows, MaxCols>& value) {
    // The wire format is row-major regardless of Eigen's storage order.
    auto rowMajor = value.template reshaped<Eigen::RowMajor>();
    wpi::util::PackCallback<double, decltype(rowMajor)> data{rowMajor};
    wpi_proto_ProtobufMatrix msg{
        .num_rows = Rows,
        .num_cols = Cols,
        .data = data.Callback(),
    };
    return stream.Encode(msg);
  }
};
