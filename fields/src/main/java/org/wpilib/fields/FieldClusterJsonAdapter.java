// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.fields;

import io.avaje.json.JsonAdapter;
import io.avaje.json.JsonDataException;
import io.avaje.json.JsonReader;
import io.avaje.json.JsonWriter;
import io.avaje.jsonb.CustomAdapter;
import io.avaje.jsonb.Jsonb;
import io.avaje.jsonb.Types;
import java.util.ArrayList;
import java.util.List;
import org.wpilib.math.geometry.Pose3d;

/**
 * JSON adapter for {@link FieldCluster}.
 *
 * <p>Cluster members are decoded field by field rather than with the generated {@link FieldTag}
 * adapter, which would silently skip a nested "tags" key and default a missing "ID" to 0. {@link
 * FieldTargetJsonAdapter} applies the same member rules to clusters in a "field-tags" array.
 *
 * <p>This class is public only so the generated JSON component can instantiate it. It is not part
 * of the supported API.
 */
@CustomAdapter
public final class FieldClusterJsonAdapter implements JsonAdapter<FieldCluster> {
  private final JsonAdapter<Pose3d> m_poseAdapter;
  private final JsonAdapter<List<FieldTag>> m_tagsAdapter;

  /**
   * Constructs the adapter.
   *
   * @param jsonb The Jsonb instance used to look up delegate adapters.
   */
  public FieldClusterJsonAdapter(Jsonb jsonb) {
    m_poseAdapter = jsonb.adapter(Pose3d.class);
    m_tagsAdapter = jsonb.adapter(Types.listOf(FieldTag.class));
  }

  @Override
  public void toJson(JsonWriter writer, FieldCluster value) {
    writer.beginObject();
    writer.name("pose");
    m_poseAdapter.toJson(writer, value.getPose());
    writer.name("tags");
    m_tagsAdapter.toJson(writer, value.getTags());
    writer.endObject();
  }

  @Override
  public FieldCluster fromJson(JsonReader reader) {
    Pose3d pose = null;
    List<FieldTag> tags = null;

    reader.beginObject();
    while (reader.hasNextField()) {
      String fieldName = reader.nextField();
      switch (fieldName) {
        case "pose" -> pose = m_poseAdapter.fromJson(reader);
        case "tags" -> tags = readTags(reader, m_poseAdapter);
        default -> {
          reader.unmappedField(fieldName);
          reader.skipValue();
        }
      }
    }
    reader.endObject();

    if (pose == null) {
      throw new JsonDataException("cluster is missing \"pose\" at " + reader.location());
    }
    if (tags == null) {
      throw new JsonDataException("cluster is missing \"tags\" at " + reader.location());
    }
    return new FieldCluster(pose, tags);
  }

  /**
   * Reads a cluster's "tags" array, rejecting an empty array and members that are clusters
   * themselves or that lack an "ID" or "pose".
   *
   * @param reader The reader, positioned at the start of the array.
   * @param poseAdapter The adapter for member poses.
   * @return The cluster's tags.
   */
  static List<FieldTag> readTags(JsonReader reader, JsonAdapter<Pose3d> poseAdapter) {
    List<FieldTag> tags = new ArrayList<>();
    reader.beginArray();
    while (reader.hasNextElement()) {
      Integer id = null;
      Pose3d pose = null;

      reader.beginObject();
      while (reader.hasNextField()) {
        String fieldName = reader.nextField();
        switch (fieldName) {
          case "ID" -> id = reader.readInt();
          case "pose" -> pose = poseAdapter.fromJson(reader);
          case "tags" ->
              throw new JsonDataException("clusters cannot be nested at " + reader.location());
          default -> {
            reader.unmappedField(fieldName);
            reader.skipValue();
          }
        }
      }
      reader.endObject();

      if (id == null) {
        throw new JsonDataException("cluster tag needs \"ID\" at " + reader.location());
      }
      if (pose == null) {
        throw new JsonDataException("cluster tag is missing \"pose\" at " + reader.location());
      }
      tags.add(new FieldTag(id, pose));
    }
    reader.endArray();

    if (tags.isEmpty()) {
      throw new JsonDataException("cluster \"tags\" cannot be empty at " + reader.location());
    }
    return tags;
  }
}
