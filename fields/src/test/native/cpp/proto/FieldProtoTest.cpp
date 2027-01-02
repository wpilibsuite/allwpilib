// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <optional>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "wpi/fields/Field.hpp"
#include "wpi/util/SmallVector.hpp"

using namespace wpi::fields;

namespace {

const Field EXPECTED_DATA{
    "Test Field",
    "",
    "",
    {{"frc/2026-rebuilt.png", 121, 254, 1917, 3951}},
    54_ft,
    27_ft,
    "",
    std::vector{FieldTag{1, wpi::math::Pose3d{}},
                FieldTag{3, wpi::math::Pose3d{0_m, 1_m, 0_m,
                                              wpi::math::Rotation3d{
                                                  0_deg, 0_deg, 0_deg}}}},
};
}  // namespace

static std::optional<Field> Roundtrip(const Field& field) {
  wpi::util::ProtobufMessage<Field> message;
  wpi::util::SmallVector<uint8_t, 256> buf;
  REQUIRE(message.Pack(buf, field));
  return message.Unpack(buf);
}

static Field MakeField(std::vector<FieldTag> tags,
                       std::vector<FieldCluster> clusters) {
  return Field{"Test Field", "2026", "Game",          std::nullopt,       54_ft,
               27_ft,        "Test", std::move(tags), std::move(clusters)};
}

static const FieldCluster CLUSTER{
    wpi::math::Pose3d{1_m, 2_m, 3_m, wpi::math::Rotation3d{}},
    {FieldTag{5, wpi::math::Pose3d{1_m, 2.1_m, 3_m, wpi::math::Rotation3d{}}},
     FieldTag{6, wpi::math::Pose3d{1_m, 1.9_m, 3_m, wpi::math::Rotation3d{}}}}};

TEST_CASE("FieldProtoTest RoundtripClusterOnly", "[fields]") {
  const Field field = MakeField({}, {CLUSTER});
  auto unpacked = Roundtrip(field);
  REQUIRE(unpacked.has_value());

  CHECK(*unpacked == field);
  CHECK(unpacked->HasTags());
  auto poses = unpacked->GetTargetTagPoses(5);
  REQUIRE(poses.has_value());
  CHECK(poses->size() == 2);
}

TEST_CASE("FieldProtoTest RoundtripTagsAndClusters", "[fields]") {
  const FieldCluster other{
      wpi::math::Pose3d{-1_m, 0_m, 1_m, wpi::math::Rotation3d{}},
      {FieldTag{8,
                wpi::math::Pose3d{-1_m, 0_m, 1_m, wpi::math::Rotation3d{}}}}};
  const Field field = MakeField(
      {FieldTag{1, wpi::math::Pose3d{}},
       FieldTag{3, wpi::math::Pose3d{0_m, 1_m, 0_m, wpi::math::Rotation3d{}}}},
      {CLUSTER, other});
  auto unpacked = Roundtrip(field);
  REQUIRE(unpacked.has_value());

  CHECK(*unpacked == field);
  CHECK(unpacked->GetIndividualTags().size() == 2);
  CHECK(unpacked->GetTagClusters().size() == 2);
}

TEST_CASE("FieldProtoTest DuplicateTagIdFailsToDecode", "[fields]") {
  // A standalone tag with the same ID as a cluster member. Field's constructor
  // rejects this, so add the tag to the encoded message: repeated fields can be
  // appended to.
  wpi::util::ProtobufMessage<Field> message;
  wpi::util::SmallVector<uint8_t, 256> buf;
  REQUIRE(message.Pack(buf, MakeField({}, {CLUSTER})));

  wpi::util::ProtobufMessage<FieldTag> tagMessage;
  wpi::util::SmallVector<uint8_t, 128> tagBuf;
  REQUIRE(tagMessage.Pack(tagBuf, FieldTag{5, wpi::math::Pose3d{}}));
  REQUIRE(tagBuf.size() < 128);  // so its length fits in one byte
  buf.push_back(7 << 3 | 2);     // ProtobufField.tags, length-delimited
  buf.push_back(tagBuf.size());
  buf.append(tagBuf.begin(), tagBuf.end());

  std::optional<Field> unpacked;
  REQUIRE_NOTHROW(unpacked = message.Unpack(buf));
  CHECK_FALSE(unpacked.has_value());
}

TEST_CASE("FieldProtoTest Roundtrip", "[fields]") {
  wpi::util::ProtobufMessage<decltype(EXPECTED_DATA)> message;
  wpi::util::SmallVector<uint8_t, 256> buf;

  REQUIRE(message.Pack(buf, EXPECTED_DATA));
  auto unpacked_data = message.Unpack(buf);
  REQUIRE(unpacked_data.has_value());

  REQUIRE(unpacked_data->GetLength() == EXPECTED_DATA.GetLength());
  REQUIRE(unpacked_data->GetWidth() == EXPECTED_DATA.GetWidth());

  REQUIRE(unpacked_data->GetTags() == EXPECTED_DATA.GetTags());
}
