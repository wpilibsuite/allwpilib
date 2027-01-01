// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/fields/FieldCluster.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/fields/Field.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/util/json.hpp"

using namespace wpi::fields;

namespace {

const wpi::math::Pose3d kClusterPose{
    1_m, 2_m, 0.5_m, wpi::math::Rotation3d{0_deg, 0_deg, 90_deg}};

// Offset of tag 6 from the cluster's pose.
const wpi::math::Transform3d kTag6Offset{
    0_m, 0.3_m, 0_m, wpi::math::Rotation3d{0_deg, 0_deg, 10_deg}};

// Cluster tag poses are field-relative, like standalone tags.
const FieldCluster kCluster{
    kClusterPose,
    {FieldTag{5, kClusterPose}, FieldTag{6, kClusterPose + kTag6Offset}}};

const FieldTag kStandaloneTag{1, wpi::math::Pose3d{}};

Field MakeField() {
  return Field{"2027 FRC Cluster Field",
               "2027",
               "Cluster Field",
               std::nullopt,
               54_ft,
               27_ft,
               "frc",
               std::vector{kStandaloneTag},
               std::vector{kCluster}};
}

Field Parse(std::string_view text) {
  return wpi::util::json::parse(text).value().get<Field>();
}

}  // namespace

TEST_CASE("FieldClusterTest ClustersSerializeIntoFieldTags",
          "[field-cluster][json]") {
  auto field = MakeField();

  wpi::util::json json = field;
  CHECK_FALSE(json.contains("field-clusters"));
  REQUIRE(json.contains("field-tags"));
  const auto& entries = json.at("field-tags").get_array();
  REQUIRE(entries.size() == 2);
  CHECK(entries[0].contains("ID"));
  CHECK(entries[1].contains("tags"));

  Field deserialized;
  CHECK_NOTHROW(deserialized = json.get<Field>());
  CHECK(field == deserialized);
  CHECK(
      std::ranges::equal(deserialized.GetTagClusters(), std::vector{kCluster}));
}

TEST_CASE("FieldClusterTest ParsesClusterEntry", "[field-cluster][json]") {
  auto field = Parse(R"({
    "name": "Cluster", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [
      {"pose": {"translation": {"x": 1.0, "y": 0.0, "z": 0.0},
                "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
       "tags": [{"ID": 4,
                 "pose": {"translation": {"x": 1.0, "y": 0.5, "z": 0.0},
                          "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]}
    ]
  })");

  CHECK(field.HasTags());
  CHECK(field.GetIndividualTags().empty());
  REQUIRE(field.GetTagClusters().size() == 1);
  CHECK(field.GetTagPose(4) ==
        wpi::math::Pose3d{1_m, 0.5_m, 0_m, wpi::math::Rotation3d{}});
}

TEST_CASE("FieldClusterTest RejectsAmbiguousEntries", "[field-cluster][json]") {
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"ID": 1, "tags": [],
                    "pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]
  })"),
                  std::invalid_argument);
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]
  })"),
                  std::invalid_argument);
}

TEST_CASE("FieldClusterTest RejectsInvalidClusterMembers",
          "[field-cluster][json]") {
  // Nested cluster
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
                    "tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                                       "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
                              "tags": [{"ID": 5,
                                        "pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                                                 "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]}]}]
  })"),
                  std::invalid_argument);
  // Member with both "ID" and "tags"
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
                    "tags": [{"ID": 5, "tags": [],
                              "pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                                       "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]}]
  })"),
                  std::invalid_argument);
  // Member without "ID"
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
                    "tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                                       "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]}]
  })"),
                  std::invalid_argument);
}

// The field generator applies the same rule to bundled layouts.
TEST_CASE("FieldClusterTest RejectsEmptyCluster", "[field-cluster][json]") {
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
                    "tags": []}]
  })"),
                  std::invalid_argument);
}

TEST_CASE("FieldClusterTest ConstructorRejectsEmptyCluster",
          "[field-cluster]") {
  CHECK_THROWS_AS((Field{"Bad",
                         "2027",
                         "Test",
                         std::nullopt,
                         16_m,
                         8_m,
                         "frc",
                         {},
                         {kCluster, FieldCluster{kClusterPose, {}}}}),
                  std::invalid_argument);
}

TEST_CASE("FieldClusterTest RejectsDuplicateTagIds", "[field-cluster]") {
  auto make = [](std::vector<FieldTag> tags,
                 std::vector<FieldCluster> clusters) {
    return Field{"Bad", "2027", "Test",          std::nullopt,       16_m,
                 8_m,   "frc",  std::move(tags), std::move(clusters)};
  };
  // Standalone tag and cluster member share an ID
  CHECK_THROWS_AS(make({FieldTag{5, wpi::math::Pose3d{}}}, {kCluster}),
                  std::invalid_argument);
  // Two members of one cluster share an ID
  CHECK_THROWS_AS(
      make({}, {FieldCluster{kClusterPose,
                             {FieldTag{5, kClusterPose},
                              FieldTag{5, kClusterPose + kTag6Offset}}}}),
      std::invalid_argument);
  // Two clusters share an ID
  CHECK_THROWS_AS(make({}, {kCluster, kCluster}), std::invalid_argument);
  // Two standalone tags share an ID
  CHECK_THROWS_AS(make({kStandaloneTag, kStandaloneTag}, {}),
                  std::invalid_argument);

  // Loading from JSON applies the same check
  CHECK_THROWS_AS(Parse(R"({
    "name": "Bad", "season": "2027", "game": "Test", "program": "frc",
    "field-dimensions": {"length": 16.0, "width": 8.0},
    "field-tags": [{"ID": 5,
                    "pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}},
                   {"pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                             "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}},
                    "tags": [{"ID": 5,
                              "pose": {"translation": {"x": 0.0, "y": 0.0, "z": 0.0},
                                       "rotation": {"quaternion": {"W": 1.0, "X": 0.0, "Y": 0.0, "Z": 0.0}}}}]}]
  })"),
                  std::invalid_argument);
}

TEST_CASE("FieldClusterTest DeserializeWithoutClusters",
          "[field-cluster][json]") {
  auto field = Parse(R"({
    "name": "2027 FRC Clusterless Field",
    "season": "2027",
    "game": "Clusterless Field",
    "field-dimensions": {
      "length": 3.0,
      "width": 2.0
    },
    "program": "frc"
  })");

  CHECK_FALSE(field.HasTags());
  CHECK(field.GetTagClusters().empty());
  CHECK_FALSE(field.GetTargetTagPoses(1));
}

TEST_CASE("FieldClusterTest TagGetters", "[field-cluster]") {
  auto field = MakeField();

  CHECK(field.GetTags() ==
        std::vector{kStandaloneTag, kCluster.tags[0], kCluster.tags[1]});
  REQUIRE(field.GetIndividualTags().size() == 1);
  CHECK(field.GetIndividualTags()[0] == kStandaloneTag);
  CHECK(field.GetTagPose(6) == kCluster.tags[1].pose);
}

TEST_CASE("FieldClusterTest TargetTagPoses", "[field-cluster][pose]") {
  auto field = MakeField();

  auto clusterPoses = field.GetTargetTagPoses(6);
  REQUIRE(clusterPoses);
  CHECK(*clusterPoses ==
        std::map<int, wpi::math::Pose3d>{{5, kCluster.tags[0].pose},
                                         {6, kCluster.tags[1].pose}});

  auto singlePoses = field.GetTargetTagPoses(1);
  REQUIRE(singlePoses);
  CHECK(*singlePoses ==
        std::map<int, wpi::math::Pose3d>{{1, kStandaloneTag.pose}});

  CHECK_FALSE(field.GetTargetTagPoses(99));
}

TEST_CASE("FieldClusterTest TargetTagPosesUseOrigin", "[field-cluster][pose]") {
  auto field = MakeField();
  field.SetOrigin(Field::OriginPosition::BLUE_ALLIANCE_WALL_RIGHT_SIDE);

  auto poses = field.GetTargetTagPoses(5);
  REQUIRE(poses);
  CHECK(poses->at(5) == kCluster.tags[0].pose.RelativeTo(field.GetOrigin()));
  CHECK(poses->at(6) == kCluster.tags[1].pose.RelativeTo(field.GetOrigin()));
}

TEST_CASE("FieldClusterTest TagOffsets", "[field-cluster][pose]") {
  CHECK(kCluster.ContainsTag(5));
  CHECK_FALSE(kCluster.ContainsTag(1));

  auto offsets = kCluster.GetTagOffsets();
  REQUIRE(offsets.size() == 2);
  CHECK(offsets.at(5) == wpi::math::Transform3d{});
  CHECK(offsets.at(6) == kTag6Offset);
}

TEST_CASE("FieldClusterTest CopyKeepsClusters", "[field-cluster]") {
  auto field = MakeField();
  Field copy{field};

  CHECK(std::ranges::equal(copy.GetTagClusters(), field.GetTagClusters()));
  CHECK(copy == field);
}

TEST_CASE("FieldClusterTest MovedFromClustersAreEmpty", "[field-cluster]") {
  auto field = MakeField();
  {
    Field moved{std::move(field)};
    CHECK(moved.HasTags());
    CHECK(moved.GetTagClusters().size() == 1);
  }

  CHECK_FALSE(field.HasTags());
  CHECK(field.GetTagClusters().empty());
  CHECK_FALSE(field.GetTargetTagPoses(5));
}
