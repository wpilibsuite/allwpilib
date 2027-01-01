// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import org.wpilib.fields.proto.FieldClusterProto;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Transform3d;
import org.wpilib.util.protobuf.ProtobufSerializable;

/**
 * A rigid group of tags that share a cluster pose.
 *
 * <p>Tag poses are in field coordinates, like standalone {@link FieldTag FieldTags}. Each tag's
 * offset from the cluster is derived from the cluster pose; see {@link #getTagOffsets()}.
 */
public final class FieldCluster implements FieldTarget, ProtobufSerializable {
  // Not @Json: FieldClusterJsonAdapter reads and writes this class so it can validate members.
  private final Pose3d m_pose;
  private final List<FieldTag> m_tags;

  /**
   * Constructs a field cluster.
   *
   * @param pose The cluster's pose in field coordinates.
   * @param tags The tags in this cluster, with poses in field coordinates.
   * @throws IllegalArgumentException if tags is empty.
   */
  public FieldCluster(Pose3d pose, List<FieldTag> tags) {
    m_pose = Objects.requireNonNull(pose, "pose");
    m_tags = List.copyOf(Objects.requireNonNull(tags, "tags"));
    if (m_tags.isEmpty()) {
      throw new IllegalArgumentException("cluster tags cannot be empty");
    }
  }

  @Override
  public Pose3d getPose() {
    return m_pose;
  }

  /**
   * Returns the tags in this cluster, with poses in field coordinates.
   *
   * @return The tags in this cluster.
   */
  public List<FieldTag> getTags() {
    return m_tags;
  }

  @Override
  public boolean containsTag(int id) {
    for (FieldTag tag : m_tags) {
      if (tag.getID() == id) {
        return true;
      }
    }
    return false;
  }

  @Override
  public Map<Integer, Pose3d> getTagPoses() {
    Map<Integer, Pose3d> poses = new LinkedHashMap<>();
    for (FieldTag tag : m_tags) {
      poses.put(tag.getID(), tag.getPose());
    }
    return poses;
  }

  /**
   * Returns the transform from the cluster pose to each tag, keyed by tag ID.
   *
   * @return The transform from the cluster pose to each tag.
   */
  public Map<Integer, Transform3d> getTagOffsets() {
    Map<Integer, Transform3d> offsets = new LinkedHashMap<>();
    for (FieldTag tag : m_tags) {
      offsets.put(tag.getID(), new Transform3d(m_pose, tag.getPose()));
    }
    return offsets;
  }

  @Override
  public boolean equals(Object obj) {
    return obj instanceof FieldCluster other
        && m_pose.equals(other.m_pose)
        && m_tags.equals(other.m_tags);
  }

  @Override
  public int hashCode() {
    return Objects.hash(m_pose, m_tags);
  }

  @Override
  public String toString() {
    return "FieldCluster(pose: " + m_pose + ", tags: " + m_tags + ")";
  }

  /** FieldCluster protobuf for serialization. */
  public static final FieldClusterProto proto = new FieldClusterProto();
}
