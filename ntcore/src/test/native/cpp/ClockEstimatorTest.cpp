// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "net/ClockEstimator.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "wpi/util/scope"
#include "wpi/util/timestamp.hpp"

using namespace std::chrono_literals;
using std::chrono::nanoseconds;
using namespace wpi::tsp;
using State = ClockModel::State;

static constexpr nanoseconds START{(int64_t{1} << 54) + 123};
static constexpr auto OFFSET = -1s - 123ns;
static constexpr auto MAX_OFFSET = (nanoseconds::max)();

static ClockEstimator Locked() {
  ClockEstimator clock;
  for (int i = 0; i < 8; ++i) {
    clock.Update({START + (i - 7) * 10ms, OFFSET, 40us});
  }
  REQUIRE(clock.GetModel().state == State::TRACKING);
  return clock;
}

TEST_CASE("TSP subtracts server processing and validates all four times",
          "[ntcore][clock-estimator]") {
  auto m = ClockSample::Measure(1000, 789, 1789, 2046);
  REQUIRE(m);
  CHECK(m->offset == -234ns);
  CHECK(m->rtt == 46ns);
  CHECK(m->time == 2046ns);
  CHECK(ClockSample::Measure(10, 10, 10, 10)->offset == 0ns);
  CHECK(ClockSample::Measure(0, INT64_MAX, INT64_MAX, 0)->offset == MAX_OFFSET);
  CHECK(ClockSample::Measure(INT64_MAX, 0, 0, INT64_MAX)->offset ==
        -MAX_OFFSET);
  CHECK_FALSE(ClockSample::Measure(20, 10, 10, 19));
  CHECK_FALSE(ClockSample::Measure(20, 10, 9, 21));
  CHECK_FALSE(ClockSample::Measure(20, 10, 12, 21));
  CHECK_FALSE(ClockSample::Measure(20, 10, 10, UINT64_MAX));
  CHECK_FALSE(ClockSample::Measure(20, 10, UINT64_MAX, 21));
}

TEST_CASE("TSP withholds the first estimate until fast samples agree",
          "[ntcore][clock-estimator]") {
  ClockEstimator clock;
  constexpr nanoseconds LARGE{(int64_t{1} << 54) + 7};
  // Three delayed replies, two fast but incorrect offsets, three good ones.
  for (int i = 0; i < 7; ++i) {
    CHECK_FALSE(clock.Update(
        {i * 10ms, LARGE + (i < 5 ? 1ms : 0ns), i < 3 ? 5ms : 40us}));
    CHECK_FALSE(clock.GetModel().IsValid());
  }
  REQUIRE(clock.Update({70ms, LARGE, 40us}));
  auto model = clock.GetModel();
  CHECK(model.state == State::TRACKING);
  CHECK(model.offset == LARGE);
  CHECK(model.rtt2 == 20us);
}

TEST_CASE("TSP acquisition distinguishes repeated receive times from rollback",
          "[ntcore][clock-estimator]") {
  ClockEstimator clock;
  for (int i = 0; i < 7; ++i) {
    CHECK_FALSE(clock.Update({START + i * 20ms, OFFSET, 0ns}));
  }

  SECTION("A cached NT timestamp counts only once") {
    CHECK_FALSE(clock.Update({START + 120ms, OFFSET, 0ns}));
    REQUIRE(clock.Update({START + 140ms, OFFSET, 0ns}));
  }
  SECTION("A local clock rollback requires a fresh burst") {
    for (int i = 0; i < 7; ++i) {
      CHECK_FALSE(clock.Update({START + i * 10ms, OFFSET, 0ns}));
    }
    REQUIRE(clock.Update({START + 70ms, OFFSET, 0ns}));
  }
  CHECK(clock.GetModel().state == State::TRACKING);
}

TEST_CASE("TSP never locks from scattered or obsolete measurements",
          "[ntcore][clock-estimator]") {
  ClockEstimator clock;
  for (int i = 0; i < 15; ++i) {
    CHECK_FALSE(clock.Update({i * 10ms, i * 1ms, 40us}));
  }
  for (int i = 1; i < 10; ++i) {
    CHECK_FALSE(clock.Update({i * 1s, OFFSET, 40us}));
  }
  CHECK_FALSE(clock.GetModel().IsValid());
}

TEST_CASE("TSP tracks drift without stepping at updates",
          "[ntcore][clock-estimator]") {
  auto ppm = GENERATE(-80, 20, 100);
  auto clock = Locked();
  for (int i = 1; i <= 120; ++i) {
    auto t = START + i * 250ms;
    auto before = clock.GetModel().OffsetAt(t);
    if (i % 5 == 0) {
      CHECK_FALSE(clock.Update({t, OFFSET + 2ms, 5ms}));
    } else {
      REQUIRE(clock.Update({t, OFFSET + i * 250ns * ppm, 40us}));
    }
    CHECK(clock.GetModel().OffsetAt(t) == before);
  }
  auto model = clock.GetModel();
  CHECK(std::abs(model.driftPpm - ppm) < 0.01);
  CHECK(std::chrono::abs(model.OffsetAt(START + 30s) - OFFSET - 30us * ppm) <
        100ns);
}

TEST_CASE("TSP rounds the combined drift and slew and saturates offsets",
          "[ntcore][clock-estimator]") {
  ClockModel model{State::TRACKING, START, 0ns, 0ns, 1, 1ns};
  CHECK(model.OffsetAt(START - 500us) == -1ns);
  CHECK(model.OffsetAt(START + 500ms) == 501ns);
  CHECK(model.OffsetAt(START + 2s) == 2us + 1ns);

  model.offset = MAX_OFFSET - 1ns;
  CHECK(model.OffsetAt(START + 1s) == MAX_OFFSET);
  model.offset = -MAX_OFFSET;
  CHECK(model.OffsetAt(START - 1s) == -MAX_OFFSET);
}

TEST_CASE("TSP distinguishes elapsed time from a local clock step",
          "[ntcore][clock-estimator]") {
  auto clock = Locked();
  const auto& model = clock.GetModel();
  // Two seconds of packet loss at the drift limit still permit holdover.
  CHECK(model.StateAt({START + 2s, 400us}) == State::HOLDOVER);
  CHECK(model.IsValidAt({START + 2s, 1ms}));
  CHECK_FALSE(model.IsValidAt({START + 2s, 1ms + 1ns}));
  CHECK_FALSE(model.IsValidAt({START + 2s, -2s}));
  REQUIRE(clock.Advance({START + 2s, 2s}));
  CHECK(model.state == State::STALE);

  for (int i = 1; i <= 8; ++i) {
    CHECK_FALSE(model.IsValid());
    clock.Update({START + 2s + i * 10ms, OFFSET - 2s, 40us, 2s});
  }
  CHECK(model.IsValidAt({START + 2100ms, 2s}));
  CHECK(model.offset == OFFSET - 2s);
  REQUIRE(clock.Update({START + 2350ms, OFFSET - 2s, 40us, 2s}));
  CHECK(model.IsValidAt({START + 2400ms, 2s}));
}

TEST_CASE("TSP restarts an acquisition burst across a short step",
          "[ntcore][clock-estimator]") {
  ClockEstimator clock;
  for (int i = 0; i < 7; ++i) {
    CHECK_FALSE(clock.Update({START + i * 10ms, OFFSET, 40us}));
  }
  for (int i = 0; i < 8; ++i) {
    CHECK_FALSE(clock.GetModel().IsValid());
    clock.Update({START + 90ms + i * 10ms, OFFSET - 20ms, 40us, 20ms});
  }
  CHECK(clock.GetModel().offset == OFFSET - 20ms);
  CHECK(clock.GetModel().IsValidAt({START + 170ms, 20ms}));
}

TEST_CASE("Capture clock distinguishes steps from offset corrections",
          "[ntcore][clock-estimator]") {
  CaptureClock clock;
  ClockModel model{State::TRACKING, START, OFFSET};
  clock.SetModel(model);
  REQUIRE(clock.CanSend({START + 40ms}));

  SECTION("Use the first failed send check to locate a short step") {
    model.state = State::STALE;
    clock.SetModel(model);
    CHECK_FALSE(clock.CanSend({START + 90ms, 20ms}));
    CHECK_FALSE(clock.CanSend({START + 140ms, 20ms}));
    model = {State::TRACKING, START + 150ms, OFFSET - 20ms};
    model.steadyOffset = 20ms;
    clock.SetModel(model);
    CHECK(clock.OffsetAt(START + 70ms) == OFFSET);
    CHECK(clock.OffsetAt(START + 70ms + 1ns) == OFFSET - 20ms);
    CHECK(clock.OffsetAt(START + 90ms) == OFFSET - 20ms);

    // The next step must not overwrite either earlier mapping.
    model = {State::TRACKING, START + 2500ms, OFFSET - 2020ms};
    model.steadyOffset = 2020ms;
    clock.SetModel(model);
    CHECK(clock.OffsetAt(START + 45ms) == OFFSET);
    CHECK(clock.OffsetAt(START + 175ms) == OFFSET - 20ms);
    CHECK(clock.OffsetAt(START + 2300ms) == OFFSET - 2020ms);
  }

  SECTION("A replacement clock records the first post-step timestamp") {
    wpi::util::scope_exit cleanup{[] { wpi::util::SetNowImpl(nullptr); }};
    wpi::util::SetNowImpl([]() -> int64_t { return (START + 100ms).count(); });
    model = {State::TRACKING, START + 250ms, OFFSET - 20ms};
    model.steadyOffset = 20ms;
    clock.SetModel(model);
    CHECK(clock.OffsetAt(START + 80ms) == OFFSET);
    CHECK(clock.OffsetAt(START + 100ms) == OFFSET - 20ms);
  }

  SECTION("A UDP outage or a server step keeps a single local timeline") {
    model.state = State::STALE;
    clock.SetModel(model);
    auto correction = GENERATE(nanoseconds{50us}, nanoseconds{2s});
    model = {State::TRACKING, START + 4s, OFFSET + correction};
    model.steadyOffset = 100us;
    clock.SetModel(model);
    CHECK(clock.OffsetAt(START + 10ms) == OFFSET + correction);
  }
}

TEST_CASE("TSP snapshots age before the next worker tick",
          "[ntcore][clock-estimator]") {
  auto clock = Locked();
  const auto& model = clock.GetModel();
  CHECK(model.StatusAt({START + 1s - 1ns}).state == State::TRACKING);
  auto held = model.StatusAt({START + 1s});
  CHECK(held.state == State::HOLDOVER);
  CHECK(held.valid);
  CHECK(held.serverTimeOffset == OFFSET.count());
  for (auto time : {START - 1ns, START + 3s, START + 30s}) {
    auto expired = model.StatusAt({time});
    CHECK(expired.state == State::STALE);
    CHECK_FALSE(expired.valid);
    CHECK(expired.serverTimeOffset == 0);
  }
  // Taking snapshots does not consume the worker's transition.
  CHECK(model.state == State::TRACKING);
  REQUIRE(clock.Advance({START + 30s}));
  CHECK(model.state == State::STALE);

  for (auto state : {State::COARSE, State::SERVER, State::UNSYNCHRONIZED}) {
    ClockModel other{state, START};
    auto status = other.StatusAt({START + 30s});
    CHECK(status.state == state);
    CHECK(status.valid == other.IsValid());
  }
}

TEST_CASE("TSP holds over brief loss and requires a fresh burst after expiry",
          "[ntcore][clock-estimator]") {
  auto clock = Locked();
  auto uncertainty = clock.GetModel().UncertaintyAt(START);
  CHECK_FALSE(clock.Advance({START + 1s - 1ns}));
  CHECK(clock.Advance({START + 1s}));
  auto status = clock.GetModel().StatusAt({START + 1s});
  CHECK(status.state == State::HOLDOVER);
  CHECK(status.valid);
  CHECK(nanoseconds{status.sampleAge} == 1s);
  CHECK(nanoseconds{status.uncertainty} > uncertainty);
  CHECK(clock.GetModel().IsValid());
  CHECK(clock.GetModel().UncertaintyAt(START + 1s) > uncertainty);
  CHECK(clock.Update({START + 1250ms, OFFSET, 40us}));
  CHECK(clock.GetModel().state == State::TRACKING);
  CHECK(clock.GetModel().IsValidAt({START + 4250ms - 1ns}));
  CHECK_FALSE(clock.GetModel().IsValidAt({START + 4250ms}));
  CHECK(clock.Advance({START + 4250ms}));
  CHECK(clock.GetModel().state == State::STALE);
  CHECK_FALSE(clock.GetModel().StatusAt({START + 4250ms}).valid);
  for (int i = 0; i < 8; ++i) {
    CHECK_FALSE(clock.GetModel().IsValid());
    clock.Update({START + 4300ms + i * 10ms, OFFSET + 1ms, 40us});
  }
  CHECK(clock.GetModel().state == State::TRACKING);
  CHECK(clock.GetModel().offset == OFFSET + 1ms);
}

TEST_CASE("TSP rejects isolated errors and invalidates sustained clock steps",
          "[ntcore][clock-estimator]") {
  auto clock = Locked();
  CHECK_FALSE(clock.Update({START + 250ms, MAX_OFFSET, 40us}));
  CHECK(clock.Update({START + 500ms, OFFSET, 40us}));
  for (int i = 3; i <= 5; ++i) {
    REQUIRE(clock.GetModel().IsValid());
    clock.Update({START + i * 250ms, OFFSET + 10ms, 40us});
  }
  CHECK(clock.GetModel().state == State::STALE);
  CHECK_FALSE(clock.GetModel().IsValid());
  clock = Locked();
  CHECK(clock.Advance({START - 1ms}));
  CHECK_FALSE(clock.GetModel().IsValid());
}
