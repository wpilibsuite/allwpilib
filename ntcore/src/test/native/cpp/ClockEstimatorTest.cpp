// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/ClockEstimator.hpp"

#include <cmath>
#include <cstdint>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using namespace wpi::tsp;
using State = ClockModel::State;

static constexpr int64_t MS = 1'000'000;
static constexpr int64_t START = (int64_t{1} << 54) + 123;
static constexpr int64_t OFFSET = -1'000'000'123;

static ClockEstimator Locked() {
  ClockEstimator clock;
  for (int i = 0; i < 8; ++i) {
    clock.Update({START + (i - 7) * 10 * MS, OFFSET, 40'000});
  }
  REQUIRE(clock.GetModel().state == State::TRACKING);
  return clock;
}

TEST_CASE("TSP subtracts server processing and validates all four times",
          "[ntcore][clock-estimator]") {
  auto m = ClockSample::Measure(1000, 789, 1789, 2046);
  REQUIRE(m);
  CHECK(m->offset == -234);
  CHECK(m->rtt == 46);
  CHECK(m->time == 2046);
  CHECK(ClockSample::Measure(10, 10, 10, 10)->offset == 0);
  CHECK(ClockSample::Measure(0, INT64_MAX, INT64_MAX, 0)->offset == INT64_MAX);
  CHECK(ClockSample::Measure(INT64_MAX, 0, 0, INT64_MAX)->offset == -INT64_MAX);
  CHECK_FALSE(ClockSample::Measure(20, 10, 10, 19));
  CHECK_FALSE(ClockSample::Measure(20, 10, 9, 21));
  CHECK_FALSE(ClockSample::Measure(20, 10, 12, 21));
  CHECK_FALSE(ClockSample::Measure(20, 10, 10, UINT64_MAX));
  CHECK_FALSE(ClockSample::Measure(20, 10, UINT64_MAX, 21));
}

TEST_CASE("TSP withholds the first estimate until fast samples agree",
          "[ntcore][clock-estimator]") {
  ClockEstimator clock;
  constexpr int64_t LARGE = (int64_t{1} << 54) + 7;
  // Three delayed replies, two fast but incorrect offsets, three good ones.
  for (int i = 0; i < 7; ++i) {
    CHECK_FALSE(clock.Update(
        {i * 10 * MS, LARGE + (i < 5 ? MS : 0), i < 3 ? 5 * MS : 40'000}));
    CHECK_FALSE(clock.GetModel().IsValid());
  }
  REQUIRE(clock.Update({70 * MS, LARGE, 40'000}));
  auto model = clock.GetModel();
  CHECK(model.state == State::TRACKING);
  CHECK(model.offset == LARGE);
  CHECK(model.rtt2 == 20'000);
}

TEST_CASE("TSP never locks from scattered or obsolete measurements",
          "[ntcore][clock-estimator]") {
  ClockEstimator clock;
  for (int i = 0; i < 15; ++i) {
    CHECK_FALSE(clock.Update({i * 10 * MS, i * MS, 40'000}));
  }
  for (int i = 1; i < 10; ++i) {
    CHECK_FALSE(clock.Update({i * 1000 * MS, OFFSET, 40'000}));
  }
  CHECK_FALSE(clock.GetModel().IsValid());
}

TEST_CASE("TSP tracks drift without stepping at updates",
          "[ntcore][clock-estimator]") {
  auto ppm = GENERATE(-80, 20, 100);
  auto clock = Locked();
  for (int i = 1; i <= 120; ++i) {
    int64_t t = START + i * 250 * MS;
    auto before = clock.GetModel().OffsetAt(t);
    if (i % 5 == 0) {
      CHECK_FALSE(clock.Update({t, OFFSET + 2 * MS, 5 * MS}));
    } else {
      REQUIRE(clock.Update({t, OFFSET + i * 250 * ppm, 40'000}));
    }
    CHECK(clock.GetModel().OffsetAt(t) == before);
  }
  auto model = clock.GetModel();
  CHECK(std::abs(model.driftPpm - ppm) < 0.01);
  CHECK(std::abs(model.OffsetAt(START + 30'000 * MS) - OFFSET - 30'000 * ppm) <
        100);
}

TEST_CASE("TSP holds over brief loss and requires a fresh burst after expiry",
          "[ntcore][clock-estimator]") {
  auto clock = Locked();
  auto uncertainty = clock.GetModel().UncertaintyAt(START);
  CHECK_FALSE(clock.Advance(START + 999 * MS));
  CHECK(clock.Advance(START + 1000 * MS));
  auto status = clock.GetModel().StatusAt(START + 1000 * MS);
  CHECK(status.state == State::HOLDOVER);
  CHECK(status.valid);
  CHECK(status.sampleAge == 1000 * MS);
  CHECK(status.uncertainty > uncertainty);
  CHECK(clock.GetModel().IsValid());
  CHECK(clock.GetModel().UncertaintyAt(START + 1000 * MS) > uncertainty);
  CHECK(clock.Update({START + 1250 * MS, OFFSET, 40'000}));
  CHECK(clock.GetModel().state == State::TRACKING);
  CHECK(clock.Advance(START + 4250 * MS));
  CHECK(clock.GetModel().state == State::STALE);
  CHECK_FALSE(clock.GetModel().StatusAt(START + 4250 * MS).valid);
  for (int i = 0; i < 8; ++i) {
    CHECK_FALSE(clock.GetModel().IsValid());
    clock.Update({START + (4300 + 10 * i) * MS, OFFSET + MS, 40'000});
  }
  CHECK(clock.GetModel().state == State::TRACKING);
  CHECK(clock.GetModel().offset == OFFSET + MS);
}

TEST_CASE("TSP rejects isolated errors and invalidates sustained clock steps",
          "[ntcore][clock-estimator]") {
  auto clock = Locked();
  CHECK_FALSE(clock.Update({START + 250 * MS, INT64_MAX, 40'000}));
  CHECK(clock.Update({START + 500 * MS, OFFSET, 40'000}));
  for (int i = 3; i <= 5; ++i) {
    REQUIRE(clock.GetModel().IsValid());
    clock.Update({START + i * 250 * MS, OFFSET + 10 * MS, 40'000});
  }
  CHECK(clock.GetModel().state == State::STALE);
  CHECK_FALSE(clock.GetModel().IsValid());
  clock = Locked();
  CHECK(clock.Advance(START - MS));
  CHECK_FALSE(clock.GetModel().IsValid());
}
