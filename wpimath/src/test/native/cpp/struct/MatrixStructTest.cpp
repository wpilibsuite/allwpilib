// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/math/linalg/struct/MatrixStruct.hpp"

#include <algorithm>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../StructTestBase.hpp"
#include "wpi/math/linalg/EigenCore.hpp"

using namespace wpi::math;

struct MatrixStructTestData {
  using Type = Matrixd<2, 3>;

  inline static const Type TEST_DATA{{1.1, 1.2, 1.3}, {1.4, 1.5, 1.6}};

  static void CheckEq(const Type& testData, const Type& data) {
    CHECK(testData == data);
  }
};

INSTANTIATE_CATCH_TYPED_TEST_SUITE_P(Matrix, StructTest, MatrixStructTestData);

TEMPLATE_TEST_CASE("MatrixStructTest RowMajorWireFormat", "[wpimath]",
                   (Matrixd<2, 3, Eigen::ColMajor>),
                   (Matrixd<2, 3, Eigen::RowMajor>)) {
  // Little-endian doubles [1, 2, 3, 4, 5, 6] in row-major order.
  // Keep this fixture in sync with the Java MatrixStructTest.
  constexpr uint8_t ROW_MAJOR_STRUCT[] = {
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x3f, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x40,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x40, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x14, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x18, 0x40};
  const TestType matrix{{1, 2, 3}, {4, 5, 6}};

  SECTION("Pack") {
    uint8_t buf[wpi::util::GetStructSize<TestType>()];
    wpi::util::PackStruct(buf, matrix);
    CHECK(std::ranges::equal(buf, ROW_MAJOR_STRUCT));
  }

  SECTION("Unpack") {
    auto unpacked = wpi::util::UnpackStruct<TestType>(ROW_MAJOR_STRUCT);
    CHECK(unpacked == matrix);
  }
}
