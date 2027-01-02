// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields.proto;

import org.wpilib.fields.FieldCluster;
import org.wpilib.fields.FieldTag;
import org.wpilib.fields.proto.detail.ProtobufFieldCluster;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.util.protobuf.Protobuf;
import us.hebi.quickbuf.Descriptors.Descriptor;

public class FieldClusterProto implements Protobuf<FieldCluster, ProtobufFieldCluster> {
  @Override
  public Class<FieldCluster> getTypeClass() {
    return FieldCluster.class;
  }

  @Override
  public Descriptor getDescriptor() {
    return ProtobufFieldCluster.getDescriptor();
  }

  @Override
  public ProtobufFieldCluster createMessage() {
    return ProtobufFieldCluster.newInstance();
  }

  @Override
  public FieldCluster unpack(ProtobufFieldCluster msg) {
    if (!msg.hasPose()) {
      throw new IllegalArgumentException("cluster is missing its pose");
    }
    return new FieldCluster(
        Pose3d.proto.unpack(msg.getPose()), Protobuf.unpackList(msg.getTags(), FieldTag.proto));
  }

  @Override
  public void pack(ProtobufFieldCluster msg, FieldCluster value) {
    Pose3d.proto.pack(msg.getMutablePose(), value.getPose());
    Protobuf.packList(msg.getMutableTags(), value.getTags(), FieldTag.proto);
  }
}
