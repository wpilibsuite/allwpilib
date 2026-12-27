// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/QuadratureEncoderSim.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "callback_helpers/TestCallbackHelpers.hpp"
#include "wpi/hal/HAL.h"
#include "wpi/hardware/rotation/QuadratureEncoder.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/deprecated.hpp"

namespace wpi::sim {

namespace {
constexpr double DEFAULT_DISTANCE_PER_PULSE = .0005;
}  // namespace

TEST_CASE("QuadratureEncoderSimTest Initialize", "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoderSim sim = QuadratureEncoderSim::CreateForIndex(0);
  sim.ResetData();

  BooleanCallback callback;
  auto cb = sim.RegisterInitializedCallback(callback.GetCallback(), false);

  QuadratureEncoder encoder(0, 1);

  CHECK(sim.GetInitialized());
  CHECK(callback.WasTriggered());
  CHECK(callback.GetLastValue());
}

TEST_CASE("QuadratureEncoderSimTest Rate", "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  encoder.SetDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

  DoubleCallback callback;
  auto cb = sim.RegisterRateCallback(callback.GetCallback(), false);
  sim.SetRate(1.91);
  CHECK(1.91 == sim.GetRate());
  CHECK(callback.WasTriggered());
  CHECK(1.91 == callback.GetLastValue());
}

TEST_CASE("QuadratureEncoderSimTest SetRateWindow", "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);

  CHECK_NOTHROW(encoder.SetRateWindow(wpi::units::millisecond_t{5}));
  CHECK_NOTHROW(encoder.SetRateWindow(wpi::units::millisecond_t{255}));
  CHECK_THROWS(encoder.SetRateWindow(wpi::units::millisecond_t{4}));
  CHECK_THROWS(encoder.SetRateWindow(wpi::units::millisecond_t{256}));
}

TEST_CASE("QuadratureEncoderSimTest ResetDataClearsRateCallbacks",
          "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  DoubleCallback callback;
  auto cb = sim.RegisterRateCallback(callback.GetCallback(), false);
  sim.SetRate(1.91);
  REQUIRE(callback.WasTriggered());

  callback.Reset();
  sim.ResetData();
  sim.SetRate(2.53);
  CHECK_FALSE(callback.WasTriggered());
}

TEST_CASE("QuadratureEncoderSimTest Count", "[wpilibc][simulation]") {
  HAL_Initialize();
  QuadratureEncoderSim::CreateForIndex(0).ResetData();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);

  encoder.SetDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

  IntCallback callback;
  auto cb = sim.RegisterCountCallback(callback.GetCallback(), false);
  sim.SetCount(3504);
  CHECK(3504 == sim.GetCount());

  CHECK(callback.WasTriggered());
  CHECK(3504 == encoder.Get());
  CHECK(3504 == QuadratureEncoderSim::CreateForChannel(0).GetCount());
  CHECK(3504 == QuadratureEncoderSim::CreateForChannel(1).GetCount());
  CHECK(encoder.GetTelemetryType() == "QuadratureEncoder");
  CHECK(3504 == callback.GetLastValue());
}

TEST_CASE("QuadratureEncoderSimTest Distance", "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  encoder.SetDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

  sim.SetDistance(229.174);
  CHECK(229.174 == sim.GetDistance());
  CHECK(229.174 == encoder.GetDistance());
}

TEST_CASE("QuadratureEncoderSimTest SetDirection", "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  encoder.SetDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

  BooleanCallback callback;
  auto cb = sim.RegisterDirectionCallback(callback.GetCallback(), false);

  sim.SetDirection(true);
  CHECK(sim.GetDirection());
  CHECK(encoder.GetDirection());
  CHECK(callback.WasTriggered());
  CHECK(callback.GetLastValue());

  sim.SetDirection(false);
  CHECK_FALSE(sim.GetDirection());
  CHECK_FALSE(encoder.GetDirection());
  CHECK(callback.WasTriggered());
  CHECK_FALSE(callback.GetLastValue());
}

TEST_CASE("QuadratureEncoderSimTest SetReverseDirection",
          "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  encoder.SetDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

  BooleanCallback callback;
  auto cb = sim.RegisterReverseDirectionCallback(callback.GetCallback(), false);

  encoder.SetReverseDirection(true);
  CHECK(sim.GetReverseDirection());
  CHECK(callback.WasTriggered());
  CHECK(callback.GetLastValue());

  encoder.SetReverseDirection(false);
  CHECK_FALSE(sim.GetReverseDirection());
  CHECK(callback.WasTriggered());
  CHECK_FALSE(callback.GetLastValue());
}

TEST_CASE("QuadratureEncoderSimTest SetDistancePerPulse",
          "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  DoubleCallback callback;
  auto cb = sim.RegisterDistancePerPulseCallback(callback.GetCallback(), false);

  sim.SetDistancePerPulse(.03405);
  CHECK(.03405 == sim.GetDistancePerPulse());
  CHECK(.03405 == encoder.GetDistancePerPulse());
  CHECK(callback.WasTriggered());
  CHECK(.03405 == callback.GetLastValue());
}

TEST_CASE("QuadratureEncoderSimTest Reset", "[wpilibc][simulation]") {
  HAL_Initialize();

  QuadratureEncoder encoder(0, 1);
  QuadratureEncoderSim sim(encoder);
  sim.ResetData();

  encoder.SetDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

  BooleanCallback callback;
  auto cb = sim.RegisterResetCallback(callback.GetCallback(), false);

  sim.SetCount(3504);
  sim.SetDistance(229.191);
  sim.SetDirection(true);

  encoder.Reset();
  CHECK(sim.GetReset());
  CHECK(callback.WasTriggered());
  CHECK(callback.GetLastValue());

  CHECK(0 == sim.GetCount());
  CHECK(0 == encoder.Get());
  CHECK(0 == sim.GetDistance());
  CHECK(0 == encoder.GetDistance());
  CHECK(sim.GetDirection());
  CHECK(encoder.GetDirection());
}

}  // namespace wpi::sim
