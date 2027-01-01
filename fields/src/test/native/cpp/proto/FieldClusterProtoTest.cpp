// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <catch2/catch_test_macros.hpp>

#include "wpi/fields/FieldCluster.hpp"
#include "wpi/util/SmallVector.hpp"

using namespace wpi::fields;

namespace {

const FieldCluster EXPECTED_DATA{
    wpi::math::Pose3d{1_m, 2_m, 3_m,
                      wpi::math::Rotation3d{0_deg, 0_deg, 90_deg}},
    {FieldTag{5, wpi::math::Pose3d{1_m, 2.1_m, 3_m, wpi::math::Rotation3d{}}},
     FieldTag{6, wpi::math::Pose3d{1_m, 1.9_m, 3_m, wpi::math::Rotation3d{}}}}};
}  // namespace

TEST_CASE("FieldClusterProtoTest Roundtrip", "[fields]") {
  wpi::util::ProtobufMessage<decltype(EXPECTED_DATA)> message;
  wpi::util::SmallVector<uint8_t, 256> buf;

  REQUIRE(message.Pack(buf, EXPECTED_DATA));
  auto unpacked_data = message.Unpack(buf);
  REQUIRE(unpacked_data.has_value());

  REQUIRE(unpacked_data->pose == EXPECTED_DATA.pose);
  REQUIRE(unpacked_data->tags == EXPECTED_DATA.tags);
}

TEST_CASE("FieldClusterProtoTest RejectsEmptyCluster", "[fields]") {
  wpi::util::ProtobufMessage<FieldCluster> message;
  wpi::util::SmallVector<uint8_t, 256> buf;

  REQUIRE(message.Pack(buf, FieldCluster{EXPECTED_DATA.pose, {}}));
  CHECK_FALSE(message.Unpack(buf).has_value());
}
