// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import java.util.Map;
import org.wpilib.math.geometry.Pose3d;

/**
 * A vision target in a field layout: either a single {@link FieldTag} or a rigid {@link
 * FieldCluster} of tags.
 *
 * <p>In JSON, both kinds live in the "field-tags" array. An entry with a "tags" key is a cluster;
 * any other entry is a single tag.
 */
public sealed interface FieldTarget permits FieldTag, FieldCluster {
  /**
   * Returns the element's pose in field coordinates.
   *
   * @return The element's pose.
   */
  Pose3d getPose();

  /**
   * Returns true if this element contains a tag with the given ID.
   *
   * @param id The tag ID.
   * @return True if this element contains a tag with the given ID.
   */
  boolean containsTag(int id);

  /**
   * Returns the field-coordinate pose of every tag in this element, keyed by tag ID.
   *
   * <p>These poses are not adjusted by {@link Field#setOrigin(Pose3d)}.
   *
   * @return The poses of every tag in this element.
   */
  Map<Integer, Pose3d> getTagPoses();
}
