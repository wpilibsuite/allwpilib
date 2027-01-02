// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/fields/Field.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/json.hpp"
#include "wpi/util/raw_ostream.hpp"

using namespace wpi::fields;

// Tag lookups assume each ID appears once across the whole field, including
// cluster members, so reject layouts that would resolve an ID ambiguously.
// Also reject empty clusters, since a saved field containing one can't be
// loaded.
static void CheckTargets(std::span<const FieldTag> tags,
                         std::span<const FieldCluster> clusters) {
  std::set<int> seen;
  auto check = [&seen](int ID) {
    if (!seen.insert(ID).second) {
      throw std::invalid_argument(std::format("duplicate tag ID {}", ID));
    }
  };
  for (const auto& tag : tags) {
    check(tag.ID);
  }
  for (const auto& cluster : clusters) {
    if (cluster.tags.empty()) {
      throw std::invalid_argument("cluster tags cannot be empty");
    }
    for (const auto& tag : cluster.tags) {
      check(tag.ID);
    }
  }
}

Field::Field(std::string_view path) {
  auto fileBuffer = wpi::util::MemoryBuffer::GetFile(path);
  if (!fileBuffer) {
    throw std::runtime_error(std::format("Cannot open file: {}", path));
  }

  auto buf = fileBuffer.value()->GetCharBuffer();
  m_json.assign(buf.begin(), buf.end());
  auto json = wpi::util::json::parse_or_throw(m_json);
  *this = json.get<Field>();
  m_json.assign(buf.begin(), buf.end());
}

Field::Field(std::string_view name, std::string_view season,
             std::string_view game, std::optional<FieldImage> image,
             wpi::units::meter_t fieldLength, wpi::units::meter_t fieldWidth,
             std::string_view program, std::vector<FieldTag> tags,
             std::vector<FieldCluster> clusters)
    : m_name{name},
      m_season{season},
      m_game{game},
      m_image{std::move(image)},
      m_fieldLength{std::move(fieldLength)},
      m_fieldWidth{std::move(fieldWidth)},
      m_program{program},
      m_hasTags{!tags.empty() || !clusters.empty()},
      m_clusters{std::move(clusters)} {
  CheckTargets(tags, m_clusters);
  SetOwnedTags(std::move(tags));
}

Field::Field(const Field& other) {
  CopyFrom(other);
}

Field& Field::operator=(const Field& other) {
  if (this != &other) {
    CopyFrom(other);
  }
  return *this;
}

Field::Field(Field&& other) noexcept {
  MoveFrom(std::move(other));
}

Field& Field::operator=(Field&& other) noexcept {
  if (this != &other) {
    MoveFrom(std::move(other));
  }
  return *this;
}

std::string_view Field::GetName() const {
  return m_name;
}

std::string_view Field::GetSeason() const {
  return m_season;
}

std::string_view Field::GetGame() const {
  return m_game;
}

bool Field::HasImage() const {
  return m_image.has_value();
}

std::optional<FieldImage> Field::GetImage() const {
  return m_image;
}

wpi::units::meter_t Field::GetLength() const {
  return m_fieldLength;
}

wpi::units::meter_t Field::GetWidth() const {
  return m_fieldWidth;
}

std::string_view Field::GetProgram() const {
  return m_program;
}

std::string_view Field::GetResourceFile() const {
  return m_resourceFile;
}

std::string_view Field::GetJson() const {
  if (!m_json.empty()) {
    return m_json;
  }
  if (m_getJson) {
    return m_getJson();
  }
  return {};
}

bool Field::HasTags() const {
  return m_hasTags;
}

std::vector<FieldTag> Field::GetTags() const {
  std::vector<FieldTag> tags{m_tags.begin(), m_tags.end()};
  for (const auto& cluster : m_clusters) {
    tags.insert(tags.end(), cluster.tags.begin(), cluster.tags.end());
  }
  return tags;
}

std::span<const FieldTag> Field::GetIndividualTags() const {
  return m_tags;
}

std::span<const FieldCluster> Field::GetTagClusters() const {
  return m_clusters;
}

void Field::SetOrigin(OriginPosition origin) {
  switch (origin) {
    case OriginPosition::FIELD_CENTER:
      SetOrigin(wpi::math::Pose3d{});
      break;
    case OriginPosition::BLUE_ALLIANCE_WALL_RIGHT_SIDE:
      SetOrigin(wpi::math::Pose3d{
          wpi::math::Translation3d{m_fieldLength / 2, m_fieldWidth / 2, 0_m},
          wpi::math::Rotation3d{0_deg, 0_deg, 180_deg}});
      break;
    case OriginPosition::RED_ALLIANCE_WALL_RIGHT_SIDE:
      SetOrigin(wpi::math::Pose3d{
          wpi::math::Translation3d{-m_fieldLength / 2, -m_fieldWidth / 2, 0_m},
          wpi::math::Rotation3d{}});
      break;
    default:
      throw std::invalid_argument("Invalid origin");
  }
}

void Field::SetOrigin(const wpi::math::Pose3d& origin) {
  m_origin = origin;
}

wpi::math::Pose3d Field::GetOrigin() const {
  return m_origin;
}

std::optional<wpi::math::Pose3d> Field::GetTagPose(int ID) const {
  for (const auto& tag : m_tags) {
    if (tag.ID == ID) {
      return tag.pose.RelativeTo(m_origin);
    }
  }
  if (const FieldCluster* cluster = FindCluster(ID)) {
    for (const auto& tag : cluster->tags) {
      if (tag.ID == ID) {
        return tag.pose.RelativeTo(m_origin);
      }
    }
  }
  return std::nullopt;
}

const FieldCluster* Field::FindCluster(int ID) const {
  for (const auto& cluster : m_clusters) {
    if (cluster.ContainsTag(ID)) {
      return &cluster;
    }
  }
  return nullptr;
}

std::optional<std::map<int, wpi::math::Pose3d>> Field::GetTargetTagPoses(
    int ID) const {
  for (const auto& [tagId, pose] : m_tags) {
    if (tagId == ID) {
      return std::map<int, wpi::math::Pose3d>{
          {tagId, pose.RelativeTo(m_origin)}};
    }
  }
  const FieldCluster* cluster = FindCluster(ID);
  if (!cluster) {
    return std::nullopt;
  }
  std::map<int, wpi::math::Pose3d> tagPoses;
  for (const auto& [ID, pose] : cluster->tags) {
    tagPoses.insert_or_assign(ID, pose.RelativeTo(m_origin));
  }
  return tagPoses;
}

void Field::Serialize(std::string_view path) const {
  std::error_code error_code;

  wpi::util::raw_fd_ostream output{path, error_code};
  if (error_code) {
    throw std::runtime_error(std::format("Cannot open file: {}", path));
  }

  wpi::util::json json = *this;
  output << json;
  output.flush();
}

bool Field::operator==(const Field& other) const {
  return GetName() == other.GetName() && m_season == other.m_season &&
         m_game == other.m_game && m_image == other.m_image &&
         m_fieldLength == other.m_fieldLength &&
         m_fieldWidth == other.m_fieldWidth && m_program == other.m_program &&
         m_hasTags == other.m_hasTags &&
         std::ranges::equal(m_tags, other.m_tags) &&
         m_clusters == other.m_clusters && m_origin == other.m_origin;
}

void Field::CopyFrom(const Field& other) {
  m_name = other.m_name;
  m_season = other.m_season;
  m_game = other.m_game;
  m_image = other.m_image;
  m_fieldLength = other.m_fieldLength;
  m_fieldWidth = other.m_fieldWidth;
  m_program = other.m_program;
  m_resourceFile = other.m_resourceFile;
  m_hasTags = other.m_hasTags;
  m_ownedTags = other.m_ownedTags;
  m_clusters = other.m_clusters;
  m_origin = other.m_origin;
  m_getJson = other.m_getJson;
  m_json = other.m_json;
  m_tags = m_ownedTags.empty() ? other.m_tags : std::span{m_ownedTags};
}

void Field::MoveFrom(Field&& other) {
  m_name = std::move(other.m_name);
  m_season = std::move(other.m_season);
  m_game = std::move(other.m_game);
  m_image = std::move(other.m_image);
  m_fieldLength = std::move(other.m_fieldLength);
  m_fieldWidth = std::move(other.m_fieldWidth);
  m_program = std::move(other.m_program);
  m_resourceFile = std::move(other.m_resourceFile);
  m_hasTags = other.m_hasTags;
  m_ownedTags = std::move(other.m_ownedTags);
  m_clusters = std::move(other.m_clusters);
  m_origin = std::move(other.m_origin);
  m_getJson = other.m_getJson;
  m_json = std::move(other.m_json);
  m_tags = m_ownedTags.empty() ? other.m_tags : std::span{m_ownedTags};

  other.m_hasTags = false;
  other.m_tags = {};
  other.m_ownedTags.clear();
  other.m_clusters.clear();
}

void Field::SetOwnedTags(std::vector<FieldTag> tags) {
  m_ownedTags = std::move(tags);
  m_tags = m_ownedTags;
}

void wpi::fields::to_json(wpi::util::json& json, const Field& field) {
  auto dimensions =
      wpi::util::json::object("length", field.m_fieldLength.value(), "width",
                              field.m_fieldWidth.value());
  json = wpi::util::json::object(
      "name", field.m_name, "season", field.m_season, "game", field.m_game,
      "field-dimensions", std::move(dimensions), "program", field.m_program);
  if (field.m_image) {
    json["field-image"] = *field.m_image;
  }
  if (field.m_hasTags) {
    // Standalone tags first, then clusters, all in one array.
    auto targets = wpi::util::json::array();
    auto& entries = targets.get_array();
    for (const auto& tag : field.m_tags) {
      entries.emplace_back(tag);
    }
    for (const auto& cluster : field.m_clusters) {
      entries.emplace_back(cluster);
    }
    json["field-tags"] = std::move(targets);
  }
}

void wpi::fields::from_json(const wpi::util::json& json, Field& field) {
  field.m_name = json.at("name").get_string();
  field.m_season = json.at("season").get_string();
  field.m_game = json.at("game").get_string();
  field.m_image = std::nullopt;
  if (json.contains("field-image")) {
    field.m_image = json.at("field-image").get<FieldImage>();
  }

  field.m_fieldLength = wpi::units::meter_t{
      json.at("field-dimensions").at("length").get_number()};
  field.m_fieldWidth =
      wpi::units::meter_t{json.at("field-dimensions").at("width").get_number()};
  field.m_program = json.at("program").get_string();
  field.m_resourceFile.clear();
  field.m_hasTags = json.contains("field-tags");
  std::vector<FieldTag> tags;
  field.m_clusters.clear();
  if (field.m_hasTags) {
    // An entry with "tags" is a cluster; an entry with "ID" is a single tag.
    for (auto&& jtarget : json.at("field-tags").get_array()) {
      bool isCluster = jtarget.contains("tags");
      bool isTag = jtarget.contains("ID");
      if (isCluster && isTag) {
        throw std::invalid_argument(
            "field-tags entry has both \"ID\" and \"tags\"");
      }
      if (isCluster) {
        field.m_clusters.emplace_back(jtarget.get<FieldCluster>());
      } else if (isTag) {
        tags.emplace_back(jtarget.get<FieldTag>());
      } else {
        throw std::invalid_argument(
            "field-tags entry needs \"ID\" (single tag) or \"tags\" (cluster)");
      }
    }
  }
  CheckTargets(tags, field.m_clusters);
  field.SetOwnedTags(std::move(tags));
  field.m_origin = {};
  field.m_getJson = nullptr;
  field.m_json.clear();
}
