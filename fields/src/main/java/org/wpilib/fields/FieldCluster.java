// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import java.util.List;

import org.wpilib.math.geometry.Pose3d;

import io.avaje.jsonb.Json;

/**
 * Metadata for an AprilTag cluster.
 */
@Json
public final class FieldCluster {
  @Json.Property("pose")
  private final Pose3d m_pose;

  @Json.Property("tags")
  private final List<FieldClusterTag> m_tags;

  @Json.Creator
  public FieldCluster(Pose3d pose, List<FieldClusterTag> tags) {
    m_pose = pose;
    m_tags = tags;
  }

  public Pose3d getPose() {
    return m_pose;
  }

  public List<FieldClusterTag> getTags() {
    return m_tags;
  }
}
