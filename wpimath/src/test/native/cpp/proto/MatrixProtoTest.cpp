// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/linalg/proto/MatrixProto.hpp"

#include <algorithm>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../ProtoTestBase.hpp"
#include "wpi/math/linalg/EigenCore.hpp"

using namespace wpi::math;

struct MatrixProtoTestData {
  using Type = Matrixd<2, 3>;

  inline static const Type TEST_DATA{{1.1, 1.2, 1.3}, {1.4, 1.5, 1.6}};

  static void CheckEq(const Type& testData, const Type& data) {
    CHECK(testData == data);
  }
};

INSTANTIATE_CATCH_TYPED_TEST_SUITE_P(Matrix, ProtoTest, MatrixProtoTestData);

TEMPLATE_TEST_CASE("MatrixProtoTest RowMajorWireFormat", "[wpimath]",
                   (Matrixd<2, 3, Eigen::ColMajor>),
                   (Matrixd<2, 3, Eigen::RowMajor>)) {
  // 2x3 ProtobufMatrix with row-major doubles [1, 2, 3, 4, 5, 6].
  // Keep this fixture in sync with the Java and Python matrix protobuf tests.
  constexpr uint8_t ROW_MAJOR_PROTO[] = {
      0x08, 0x02, 0x10, 0x03, 0x1a, 0x30, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0xf0, 0x3f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x40, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x10, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x14, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x40};
  const TestType matrix{{1, 2, 3}, {4, 5, 6}};
  wpi::util::ProtobufMessage<TestType> message;

  SECTION("Pack") {
    wpi::util::SmallVector<uint8_t, 64> buf;
    REQUIRE(message.Pack(buf, matrix));
    CHECK(std::ranges::equal(buf, ROW_MAJOR_PROTO));
  }

  SECTION("Unpack") {
    auto unpacked = message.Unpack(ROW_MAJOR_PROTO);
    REQUIRE(unpacked.has_value());
    CHECK(*unpacked == matrix);
  }
}
