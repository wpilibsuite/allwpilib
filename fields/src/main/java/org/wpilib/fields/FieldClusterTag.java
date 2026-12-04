// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Transform3d;

import io.avaje.jsonb.Json;

/** Represents a field cluster tag's metadata. */
@Json
public final class FieldClusterTag {
  @Json.Property("ID")
  private final int m_id;

  @Json.Property("pose")
  private final Pose3d m_pose;

  /**
   * Constructs a field cluster tag.
   *
   * @param ID The tag's ID.
   * @param pose The tag's pose relative to the cluster's pose.
   */
  @Json.Creator
  public FieldClusterTag(int ID, Pose3d pose) {
    m_id = ID;
    m_pose = pose;
  }

  /**
   * Returns the tag's ID.
   *
   * @return The tag's ID.
   */
  public int getID() {
    return m_id;
  }

  /**
   * Returns the tag's pose relative to the cluster's pose.
   *
   * @return The tag's pose relative to the cluster's pose.
   */
  public Pose3d getPose() {
    return m_pose;
  }

  /**
   * Returns the transform from the cluster's pose to the tag's pose.
   *
   * @return The transform from the cluster's pose to the tag's pose.
   */
  public Transform3d getTransform() {
    return new Transform3d(m_pose.getTranslation(), m_pose.getRotation());
  }
}
