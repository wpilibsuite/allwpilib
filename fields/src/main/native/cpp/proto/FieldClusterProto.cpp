// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/fields/proto/FieldClusterProto.hpp"

#include <span>
#include <utility>

#include "wpi/fields/protobuf/fields.npb.h"
#include "wpi/util/protobuf/ProtobufCallbacks.hpp"

std::optional<wpi::fields::FieldCluster>
wpi::util::Protobuf<wpi::fields::FieldCluster>::Unpack(InputStream& stream) {
  wpi::util::UnpackCallback<wpi::math::Pose3d> pose;
  wpi::util::StdVectorUnpackCallback<wpi::fields::FieldTag, SIZE_MAX> tags;
  wpi_proto_ProtobufFieldCluster msg{
      .pose = pose.Callback(),
      .tags = tags.Callback(),
  };
  if (!stream.Decode(msg)) {
    return {};
  }

  auto ipose = pose.Items();

  if (ipose.empty() || tags.Vec().empty()) {
    return {};
  }

  return wpi::fields::FieldCluster{
      ipose[0],
      std::move(tags.Vec()),
  };
}

bool wpi::util::Protobuf<wpi::fields::FieldCluster>::Pack(
    OutputStream& stream, const wpi::fields::FieldCluster& value) {
  wpi::util::PackCallback pose{&value.pose};
  wpi::util::PackCallback tags{std::span{value.tags}};
  wpi_proto_ProtobufFieldCluster msg{
      .pose = pose.Callback(),
      .tags = tags.Callback(),
  };
  return stream.Encode(msg);
}
