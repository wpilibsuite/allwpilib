// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <catch2/catch_test_macros.hpp>

#include "wpi/nt/ntcore_c.h"

TEST_CASE("C API structure version matches the header", "[ntcore][c-api]") {
  CHECK(NT_GetStructVersion() == NT_STRUCT_VERSION);
}
