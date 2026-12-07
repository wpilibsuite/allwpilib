// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/fields/FieldCluster.hpp"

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

// Tag poses are relative to the field.
const FieldCluster kCluster{
    kClusterPose,
    {FieldTag{5, kClusterPose}, FieldTag{6, kClusterPose + kTag6Offset}}};

Field MakeClusterField() {
  return Field{"2027 FRC Cluster Field",
               "2027",
               "Cluster Field",
               std::nullopt,
               54_ft,
               27_ft,
               "frc",
               {},
               std::vector{kCluster}};
}

}  // namespace

TEST_CASE("FieldClusterTest DeserializeMatches", "[field-cluster][json]") {
  auto field = MakeClusterField();

  wpi::util::json json = field;
  CHECK(json.contains("field-clusters"));
  CHECK_FALSE(json.contains("field-tags"));

  Field deserialized;
  CHECK_NOTHROW(deserialized = json.get<Field>());
  CHECK(field == deserialized);
  CHECK(deserialized.HasClusters());
  CHECK(deserialized.GetClusters() == std::vector{kCluster});
}

TEST_CASE("FieldClusterTest DeserializeWithoutClusters",
          "[field-cluster][json]") {
  auto json = wpi::util::json::parse(R"({
    "name": "2027 FRC Clusterless Field",
    "season": "2027",
    "game": "Clusterless Field",
    "field-dimensions": {
      "length": 3.0,
      "width": 2.0
    },
    "program": "frc"
  })")
                  .value();

  Field field;
  CHECK_NOTHROW(field = json.get<Field>());
  CHECK_FALSE(field.HasClusters());
  CHECK(field.GetClusters().empty());
  CHECK_FALSE(field.GetClusterTagPoses(1));
  CHECK_FALSE(field.GetClusterTagOffsets(1));
}

TEST_CASE("FieldClusterTest ClusterTagPoses", "[field-cluster][pose]") {
  auto field = MakeClusterField();

  auto poses = field.GetClusterTagPoses(6);
  REQUIRE(poses);
  CHECK(poses->size() == 2);
  CHECK(poses->at(5) == kCluster.tags[0].pose);
  CHECK(poses->at(6) == kCluster.tags[1].pose);

  CHECK_FALSE(field.GetClusterTagPoses(99));
}

TEST_CASE("FieldClusterTest ClusterTagPosesUseOrigin",
          "[field-cluster][pose]") {
  auto field = MakeClusterField();
  field.SetOrigin(Field::OriginPosition::BLUE_ALLIANCE_WALL_RIGHT_SIDE);

  auto poses = field.GetClusterTagPoses(5);
  REQUIRE(poses);
  CHECK(poses->at(5) == kCluster.tags[0].pose.RelativeTo(field.GetOrigin()));
  CHECK(poses->at(6) == kCluster.tags[1].pose.RelativeTo(field.GetOrigin()));
}

TEST_CASE("FieldClusterTest ClusterTagOffsets", "[field-cluster][pose]") {
  auto field = MakeClusterField();
  field.SetOrigin(Field::OriginPosition::RED_ALLIANCE_WALL_RIGHT_SIDE);

  auto offsets = field.GetClusterTagOffsets(5);
  REQUIRE(offsets);
  // Offsets are relative to the cluster's pose and independent of the origin.
  CHECK(offsets->at(5) == wpi::math::Pose3d{});
  CHECK(offsets->at(6) == wpi::math::Pose3d{} + kTag6Offset);

  CHECK_FALSE(field.GetClusterTagOffsets(99));
}

TEST_CASE("FieldClusterTest CopyKeepsClusters", "[field-cluster]") {
  auto field = MakeClusterField();
  Field copy{field};

  CHECK(copy.HasClusters());
  CHECK(copy.GetClusters() == field.GetClusters());
}

TEST_CASE("FieldClusterTest MovedFromClustersAreEmpty", "[field-cluster]") {
  auto field = MakeClusterField();
  {
    Field moved{std::move(field)};
    CHECK(moved.HasClusters());
    CHECK(moved.GetClusters().size() == 1);
  }

  CHECK_FALSE(field.HasClusters());
  CHECK(field.GetClusters().empty());
  CHECK_FALSE(field.GetClusterTagPoses(5));
}
