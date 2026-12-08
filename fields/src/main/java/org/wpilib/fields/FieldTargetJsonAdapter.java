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
import java.util.List;
import org.wpilib.math.geometry.Pose3d;

/**
 * JSON adapter for {@link FieldTarget}.
 *
 * <p>The concrete type is inferred from the entry's shape rather than a type discriminator, so
 * existing "field-tags" arrays remain valid: an object with a "tags" key is a {@link FieldCluster},
 * and anything else is a {@link FieldTag}.
 *
 * <p>This class is public only so the generated JSON component can instantiate it. It is not part
 * of the supported API.
 */
@CustomAdapter
public final class FieldTargetJsonAdapter implements JsonAdapter<FieldTarget> {
  private final JsonAdapter<Pose3d> m_poseAdapter;
  private final JsonAdapter<List<FieldTag>> m_clusterTagsAdapter;
  private final JsonAdapter<FieldTag> m_tagAdapter;
  private final JsonAdapter<FieldCluster> m_clusterAdapter;

  /**
   * Constructs the adapter.
   *
   * @param jsonb The Jsonb instance used to look up delegate adapters.
   */
  public FieldTargetJsonAdapter(Jsonb jsonb) {
    m_poseAdapter = jsonb.adapter(Pose3d.class);
    m_clusterTagsAdapter = jsonb.adapter(Types.listOf(FieldTag.class));
    m_tagAdapter = jsonb.adapter(FieldTag.class);
    m_clusterAdapter = jsonb.adapter(FieldCluster.class);
  }

  @Override
  public void toJson(JsonWriter writer, FieldTarget value) {
    switch (value) {
      case FieldTag tag -> m_tagAdapter.toJson(writer, tag);
      case FieldCluster cluster -> m_clusterAdapter.toJson(writer, cluster);
    }
  }

  // Streams the entry field by field. Buffering it and re-parsing with the concrete adapter does
  // not work: avaje recycles its parser per thread, so a nested parse corrupts the outer reader.
  @Override
  public FieldTarget fromJson(JsonReader reader) {
    Integer id = null;
    Pose3d pose = null;
    List<FieldTag> tags = null;

    reader.beginObject();
    while (reader.hasNextField()) {
      String fieldName = reader.nextField();
      switch (fieldName) {
        case "ID" -> id = reader.readInt();
        case "pose" -> pose = m_poseAdapter.fromJson(reader);
        case "tags" -> tags = m_clusterTagsAdapter.fromJson(reader);
        default -> {
          reader.unmappedField(fieldName);
          reader.skipValue();
        }
      }
    }
    reader.endObject();

    if (pose == null) {
      throw new JsonDataException("field-tags entry is missing \"pose\" at " + reader.location());
    }
    if (tags != null) {
      if (id != null) {
        throw new JsonDataException(
            "field-tags entry has both \"ID\" and \"tags\" at " + reader.location());
      }
      return new FieldCluster(pose, tags);
    }
    if (id == null) {
      throw new JsonDataException(
          "field-tags entry needs \"ID\" (single tag) or \"tags\" (cluster) at "
              + reader.location());
    }
    return new FieldTag(id, pose);
  }
}
