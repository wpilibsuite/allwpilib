// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Transform3d;

import io.avaje.jsonb.Json;

@Json 
public final class FieldClusterTag {
  @Json.Property("ID")
  private final int m_id;

  @Json.Property("pose")
  private final Pose3d m_pose;

  @Json.Creator
  public FieldClusterTag(int ID, Pose3d pose) {
    m_id = ID;
    m_pose = pose;
  }

  public int getID() {
    return m_id;
  }

  public Pose3d getPose() {
    return m_pose;
  }

  public Transform3d getTransform() {
    return new Transform3d(m_pose.getTranslation(), m_pose.getRotation());
  }
}
