// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "wpi/fields/FieldCluster.hpp"
#include "wpi/fields/FieldImage.hpp"
#include "wpi/fields/FieldTag.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/units/length.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/protobuf/Protobuf.hpp"

namespace wpi::util {
class json;
}  // namespace wpi::util

namespace wpi::fields {

enum class FieldId : uint32_t;

class Field;

WPILIB_DLLEXPORT
Field GetField(FieldId field);

WPILIB_DLLEXPORT
void to_json(wpi::util::json& json, const Field& field);

WPILIB_DLLEXPORT
void from_json(const wpi::util::json& json, Field& field);

/**
 * A FIRST field with optional field image metadata and optional tag poses.
 *
 * Tag poses use the field coordinate system: the origin is at field center on
 * the floor, +X points toward the blue alliance wall, +Y points left when
 * facing +X, and +Z points up. A tag pose locates the center of the tag; zero
 * rotation is upright and faces +X. Positive yaw is counterclockwise viewed
 * from above. SetOrigin() changes the reference frame returned by GetTagPose().
 *
 * In JSON, the "field-tags" array holds both standalone tags and tag clusters:
 * an entry with a "tags" key is a FieldCluster, and an entry with an "ID" key
 * is a FieldTag. When serializing, standalone tags are written before
 * clusters, so a file that interleaves them is reordered on a round trip.
 */
class WPILIB_DLLEXPORT Field final {
 public:
  /** Common origin positions for the field tag coordinate system. */
  enum class OriginPosition {
    /** Field center, with +X toward the blue alliance wall (the default). */
    FIELD_CENTER,
    /** Blue alliance wall, right side, facing into the field. */
    BLUE_ALLIANCE_WALL_RIGHT_SIDE,
    /** Red alliance wall, right side, facing into the field. */
    RED_ALLIANCE_WALL_RIGHT_SIDE,
  };

  /** Constructs an empty field object. */
  Field() = default;

  /**
   * Constructs a field with values imported from a JSON file.
   *
   * @param path Path of the JSON file to import from.
   */
  explicit Field(std::string_view path);

  /**
   * Constructs a field.
   *
   * @param name Human-readable field name.
   * @param season Field season.
   * @param game Game name.
   * @param image Field image metadata, or std::nullopt if this field has no
   *              image.
   * @param fieldLength Field length.
   * @param fieldWidth Field width.
   * @param program FIRST program.
   * @param tags Standalone field tags.
   * @param clusters Field tag clusters.
   * @throws std::invalid_argument if a tag ID appears more than once across
   *         the standalone tags and clusters, or if a cluster has no tags.
   */
  Field(std::string_view name, std::string_view season, std::string_view game,
        std::optional<FieldImage> image, wpi::units::meter_t fieldLength,
        wpi::units::meter_t fieldWidth, std::string_view program,
        std::vector<FieldTag> tags = {},
        std::vector<FieldCluster> clusters = {});

  Field(const Field& other);

  Field& operator=(const Field& other);

  Field(Field&& other) noexcept;

  Field& operator=(Field&& other) noexcept;

  /**
   * Returns the human-readable field name.
   *
   * @return Human-readable field name.
   */
  std::string_view GetName() const;

  /**
   * Returns the field season.
   *
   * @return Field season.
   */
  std::string_view GetSeason() const;

  /**
   * Returns the game name.
   *
   * @return Game name.
   */
  std::string_view GetGame() const;

  /**
   * Returns true if this field has field image metadata.
   *
   * @return True if this field has field image metadata.
   */
  bool HasImage() const;

  /**
   * Returns the field image metadata.
   *
   * @return Field image metadata, or std::nullopt if this field has no image.
   */
  std::optional<FieldImage> GetImage() const;

  /**
   * Gets the length.
   *
   * @return Length.
   */
  wpi::units::meter_t GetLength() const;

  /**
   * Gets the width.
   *
   * @return Width.
   */
  wpi::units::meter_t GetWidth() const;

  /**
   * Returns the FIRST program.
   *
   * @return FIRST program.
   */
  std::string_view GetProgram() const;

  /**
   * Returns the JSON resource path for this field relative to
   * BASE_RESOURCE_DIR.
   *
   * @return JSON resource path, or an empty string if none exists.
   */
  std::string_view GetResourceFile() const;

  /**
   * Returns the original JSON contents for this field.
   *
   * @return Original JSON contents, or an empty string if none were retained.
   */
  std::string_view GetJson() const;

  /**
   * Returns true if this field has tag metadata (standalone tags or tag
   * clusters).
   *
   * @return True if this field has tag metadata.
   */
  bool HasTags() const;

  /**
   * Returns every tag used by this field, including tags inside clusters.
   *
   * Poses are not adjusted by SetOrigin().
   *
   * @return Every tag used by this field.
   */
  std::vector<FieldTag> GetTags() const;

  /**
   * Returns the standalone tags used by this field, excluding tags inside
   * clusters.
   *
   * Poses are not adjusted by SetOrigin().
   *
   * @return The standalone tags used by this field.
   */
  std::span<const FieldTag> GetIndividualTags() const;

  /**
   * Returns the tag clusters used by this field.
   *
   * Poses are not adjusted by SetOrigin().
   *
   * @return The tag clusters used by this field.
   */
  std::span<const FieldCluster> GetTagClusters() const;

  /**
   * Sets the origin based on a predefined enumeration of coordinate frame
   * origins. The origins are calculated from the field dimensions.
   *
   * This transforms the Pose3ds returned by GetTagPose(int) to return the
   * correct pose relative to a predefined coordinate frame.
   *
   * @param origin The predefined origin.
   */
  void SetOrigin(OriginPosition origin);

  /**
   * Sets the origin for tag pose transformation.
   *
   * This transforms the Pose3ds returned by GetTagPose(int) to return the
   * correct pose relative to the provided origin.
   *
   * @param origin The new origin for tag transformations.
   */
  void SetOrigin(const wpi::math::Pose3d& origin);

  /**
   * Returns the origin used for tag pose transformation.
   *
   * @return The origin.
   */
  wpi::math::Pose3d GetOrigin() const;

  /**
   * Gets a tag pose by its ID. Tags inside clusters are included.
   *
   * @param ID The ID of the tag.
   * @return The pose corresponding to the ID that was passed in or an empty
   * optional if a tag with that ID is not found.
   */
  std::optional<wpi::math::Pose3d> GetTagPose(int ID) const;

  /**
   * Gets the poses of every tag in the target (standalone tag or tag cluster)
   * containing the tag with the given ID.
   *
   * For a standalone tag this is a one-entry map; for a cluster it contains
   * every tag in the cluster. Poses are relative to the origin set by
   * SetOrigin().
   *
   * @param ID The ID of any tag in the target.
   * @return The poses keyed by tag ID, or an empty optional if no tag with that
   * ID was found.
   */
  std::optional<std::map<int, wpi::math::Pose3d>> GetTargetTagPoses(
      int ID) const;

  /**
   * Serializes a field to a JSON file.
   *
   * @param path The path to write the JSON file to.
   */
  void Serialize(std::string_view path) const;

  /**
   * Checks equality between this Field and another object.
   */
  bool operator==(const Field& other) const;

 private:
  void CopyFrom(const Field& other);

  void MoveFrom(Field&& other);

  void SetOwnedTags(std::vector<FieldTag> tags);

  const FieldCluster* FindCluster(int ID) const;

  std::string m_name;
  std::string m_season;
  std::string m_game;
  std::optional<FieldImage> m_image;
  wpi::units::meter_t m_fieldLength;
  wpi::units::meter_t m_fieldWidth;
  std::string m_program;
  std::string m_resourceFile;
  bool m_hasTags = false;
  std::span<const FieldTag> m_tags;
  std::vector<FieldTag> m_ownedTags;
  std::vector<FieldCluster> m_clusters;
  wpi::math::Pose3d m_origin;
  std::string_view (*m_getJson)() = nullptr;
  std::string m_json;

  friend Field GetField(FieldId field);
  friend void to_json(wpi::util::json& json, const Field& field);
  friend void from_json(const wpi::util::json& json, Field& field);
  friend wpi::util::Protobuf<Field>;
};

WPILIB_DLLEXPORT
void to_json(wpi::util::json& json, const Field& field);

WPILIB_DLLEXPORT
void from_json(const wpi::util::json& json, Field& field);

}  // namespace wpi::fields

#include "wpi/fields/proto/FieldProto.hpp"
