// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "../../../../tools/BenchmarkEcho.hpp"

#include <memory>

#include <catch2/catch_test_macros.hpp>

using wpilibxrp::bench::BenchmarkEcho;

TEST_CASE("XRP benchmark requires a current accepted control echo", "[xrp]") {
  auto attempt = std::make_unique<BenchmarkEcho>();
  CHECK_FALSE(attempt->Matches(0, 0, 0));
  for (uint16_t seq = 0; seq < 11; ++seq) {
    attempt->Submit(seq, seq * 20000, false);
  }
  CHECK_FALSE(attempt->Matches(42, 1, 220000));
  CHECK_FALSE(attempt->Matches(3, 1, 220000));

  attempt->Submit(42, 230000, true);
  CHECK_FALSE(attempt->Matches(41, 1, 240000));
  CHECK_FALSE(attempt->Matches(42, 0, 229999));
  CHECK_FALSE(attempt->Matches(42, UINT16_MAX, 240000));
  CHECK_FALSE(attempt->Matches(42, 1001, 240000));
  CHECK(attempt->Matches(42, 1000, 239995));
  attempt = std::make_unique<BenchmarkEcho>();
  CHECK_FALSE(attempt->Matches(42, 1, 240000));
}

TEST_CASE("XRP benchmark distinguishes rejected and wrapped sequences",
          "[xrp]") {
  auto attempt = std::make_unique<BenchmarkEcho>();
  attempt->Submit(0, 0, true);
  CHECK(attempt->Matches(0, 0, 10));
  attempt->Submit(UINT16_MAX, 1000000, true);
  attempt->Submit(0, 1000100, false);
  CHECK(attempt->Matches(UINT16_MAX, 5, 1000200));
  CHECK_FALSE(attempt->Matches(0, 5, 1000200));
  attempt->Submit(0, 1000300, true);
  CHECK(attempt->Matches(0, 5, 1000400));
}
