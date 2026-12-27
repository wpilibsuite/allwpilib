// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "MsgPackFixture.hpp"
#include "wpi/drivers/vision/limelight/Limelight.hpp"

using wpi::limelight::FiducialTarget;
using wpi::limelight::Limelight;
using wpi::limelight::LimelightResults;
using wpi::limelight::PoseEstimate;
using wpi::limelight::PoseEstimateConfig;
using wpi::limelight::PoseEstimateType;
using namespace wpi::units::literals;

namespace {

constexpr double kEpsilon = 1e-9;
std::atomic<int> gCameraNumber{0};

Limelight Camera() {
  Limelight camera{"pose-test-" + std::to_string(++gCameraNumber)};
  return camera;
}

FiducialTarget Fiducial(int id, bool fielded, double ambiguity) {
  FiducialTarget target;
  target.fiducialId = id;
  target.fielded = fielded;
  target.ambiguity = ambiguity;
  return target;
}

LimelightResults Results(std::array<double, 6> pose,
                         std::vector<FiducialTarget> fiducials) {
  std::vector<double> p(pose.begin(), pose.end());
  LimelightResults results = Limelight::Decode(
      msgpack_fixture::Encode(msgpack_fixture::MakeMap({
          {"botpose_wpiblue", p},
          {"botpose_wpired", p},
          {"botpose_orb_wpiblue", p},
          {"botpose_orb_wpired", p},
      })),
      static_cast<int64_t>(100 * wpi::limelight::NT_TICKS_PER_SECOND));
  results.captureLatency = 5_ms;
  results.targetingLatency = 15_ms;
  results.reportedTagCount = static_cast<int>(fiducials.size());
  results.avgTagDistance = 4_m;
  results.avgTagAreaPercent = 2;
  results.fiducialTargets = std::move(fiducials);
  return results;
}

bool Has(const PoseEstimate& estimate, int flag) {
  return (estimate.rejectionFlags & flag) != 0;
}

}  // namespace

TEST_CASE(
    "LimelightPoseEstimateTest."
    "PoseUsesFieldedTagsForValidityScalingAndTimestamp",
    "[LimelightPoseEstimateTest]") {
  LimelightResults results =
      Results({1.5, 2.5, 0.2, 0, 0, 30},
              {Fiducial(7, true, 0.1), Fiducial(8, false, 0.9)});
  results.frameIndex = 314;
  results.reportedTagCount = 99;
  results.stdDevsMT2 = {1, 2, 3, 4, 5, 6};

  Limelight camera = Camera();
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(estimate.IsValid());
  CHECK(estimate.IsMT2());
  CHECK(314 == estimate.frameIndex);
  CHECK(99 == estimate.reportedTagCount);
  CHECK(1 == estimate.fieldedTagCount);
  CHECK(estimate.pose.X().value() == Catch::Approx(1.5).margin(kEpsilon));
  CHECK(estimate.pose.Y().value() == Catch::Approx(2.5).margin(kEpsilon));
  CHECK(estimate.pose.Rotation().Degrees().value() ==
        Catch::Approx(30).margin(kEpsilon));
  CHECK(estimate.timestamp.value() == Catch::Approx(99.98).margin(kEpsilon));
  CHECK(estimate.stdDevs[0] == Catch::Approx(1.2).margin(kEpsilon));
  CHECK(estimate.stdDevs[1] == Catch::Approx(1.2).margin(kEpsilon));
  CHECK(results.stdDevsMT2 == estimate.reportedStdDevs);
  REQUIRE(1u == estimate.GetFieldedFiducials().size());
  CHECK(7 == estimate.GetFieldedFiducials()[0].fiducialId);
}

TEST_CASE(
    "LimelightPoseEstimateTest.StandardDeviationScalingUsesOnlyFieldedTagCount",
    "[LimelightPoseEstimateTest]") {
  LimelightResults oneFielded = Results(
      {1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1), Fiducial(2, false, 0.1)});
  LimelightResults twoFielded = Results(
      {1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1), Fiducial(2, true, 0.1)});

  Limelight camera = Camera();
  PoseEstimate one =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, oneFielded);
  PoseEstimate two =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, twoFielded);

  CHECK(one.stdDevs[0] == Catch::Approx(1.2).margin(kEpsilon));
  CHECK(two.stdDevs[0] == Catch::Approx(1.2 / std::sqrt(2)).margin(kEpsilon));
}

TEST_CASE(
    "LimelightPoseEstimateTest.VisibleButUnfieldedTagsUseTheDedicatedRejection",
    "[LimelightPoseEstimateTest]") {
  LimelightResults results = Results(
      {1, 2, 0, 0, 0, 10}, {Fiducial(1, false, 0.2), Fiducial(2, false, 0.3)});
  results.avgTagDistance = 0_m;

  Limelight camera = Camera();
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK_FALSE(estimate.IsValid());
  CHECK(0 == estimate.fieldedTagCount);
  CHECK(Has(estimate, PoseEstimateConfig::REJECT_NO_FIELDED_TAGS));
  CHECK(Has(estimate, PoseEstimateConfig::REJECT_TAG_COUNT));
  CHECK_FALSE(Has(estimate, PoseEstimateConfig::REJECT_BAD_METADATA));
}

TEST_CASE(
    "LimelightPoseEstimateTest."
    "DefaultMt1AmbiguityAndDistanceGatesAreSingleTagOnly",
    "[LimelightPoseEstimateTest]") {
  LimelightResults oneTag =
      Results({1, 2, 0, 0, 0, 10}, {Fiducial(1, true, 0.8)});
  LimelightResults twoTags = Results(
      {1, 2, 0, 0, 0, 10}, {Fiducial(1, true, 0.8), Fiducial(2, true, 0.9)});

  Limelight camera = Camera();
  PoseEstimate one =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE, oneTag);
  PoseEstimate two =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE, twoTags);

  CHECK(Has(one, PoseEstimateConfig::REJECT_AMBIGUITY));
  CHECK(Has(one, PoseEstimateConfig::REJECT_TAG_DISTANCE));
  CHECK_FALSE(Has(two, PoseEstimateConfig::REJECT_AMBIGUITY));
  CHECK_FALSE(Has(two, PoseEstimateConfig::REJECT_TAG_DISTANCE));
  CHECK(two.IsValid());
}

TEST_CASE("LimelightPoseEstimateTest.ConfiguredRejectionReasonsAccumulate",
          "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config = PoseEstimateConfig{}
                                  .WithMinTagCount(2)
                                  .WithMaxSingleTagAmbiguity(0.5)
                                  .WithMaxAvgTagDistance(3_m)
                                  .WithMinAvgTagArea(1.0)
                                  .WithFieldBounds(17_m, 8_m)
                                  .WithFieldBoundsMargin(0_m);
  LimelightResults results =
      Results({18, 9, 0, 0, 0, 0}, {Fiducial(1, true, 0.8)});
  results.avgTagAreaPercent = 0.5;

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  int expected = PoseEstimateConfig::REJECT_TAG_COUNT |
                 PoseEstimateConfig::REJECT_AMBIGUITY |
                 PoseEstimateConfig::REJECT_TAG_DISTANCE |
                 PoseEstimateConfig::REJECT_TAG_AREA |
                 PoseEstimateConfig::REJECT_FIELD_BOUNDS;
  CHECK(expected == estimate.rejectionFlags);
  CHECK("TAG_COUNT|AMBIGUITY|TAG_DISTANCE|TAG_AREA|FIELD_BOUNDS" ==
        PoseEstimateConfig::DescribeRejection(estimate.rejectionFlags));
}

TEST_CASE("LimelightPoseEstimateTest.StructuralRejectionsRemainDistinct",
          "[LimelightPoseEstimateTest]") {
  LimelightResults missingPose =
      Results({0, 0, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});
  LimelightResults noTimestamp =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});
  noTimestamp.receiveTimestamp = 0_s;
  LimelightResults badMetadata =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});
  badMetadata.avgTagDistance = 0_m;
  LimelightResults decodeError =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});
  decodeError.error = "test decode error";

  Limelight camera = Camera();
  CHECK(Has(camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, missingPose),
            PoseEstimateConfig::REJECT_MISSING_POSE));
  CHECK(Has(camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, noTimestamp),
            PoseEstimateConfig::REJECT_NO_TIMESTAMP));
  CHECK(Has(camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, badMetadata),
            PoseEstimateConfig::REJECT_BAD_METADATA));
  CHECK(Has(camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, decodeError),
            PoseEstimateConfig::REJECT_DECODE_ERROR));
}

TEST_CASE("LimelightPoseEstimateTest.NoFilteringUsesConservativeFixedDefaults",
          "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config = PoseEstimateConfig::NoFiltering();
  LimelightResults results = Results(
      {1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1), Fiducial(2, true, 0.1)});
  results.avgTagDistance = 8_m;

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(estimate.IsValid());
  CHECK(estimate.stdDevs[0] == Catch::Approx(0.5).margin(kEpsilon));
  CHECK(estimate.stdDevs[1] == Catch::Approx(0.5).margin(kEpsilon));
  CHECK(estimate.stdDevs[2] ==
        Catch::Approx(PoseEstimateConfig::UNTRUSTED_THETA.value())
            .margin(kEpsilon));
}

TEST_CASE(
    "LimelightPoseEstimateTest.XyStandardDeviationUsesTheConfiguredMinimum",
    "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config =
      PoseEstimateConfig::NoFiltering(0.00001_m, 0.4_rad);
  LimelightResults results =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(estimate.IsValid());
  CHECK(estimate.stdDevs[0] == Catch::Approx(0.0001).margin(kEpsilon));
  CHECK(estimate.stdDevs[1] == Catch::Approx(0.0001).margin(kEpsilon));
  CHECK(estimate.stdDevs[2] == Catch::Approx(0.4).margin(kEpsilon));
}

TEST_CASE("LimelightPoseEstimateTest.NoFilteringUsesFixedStandardDeviations",
          "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config = PoseEstimateConfig::NoFiltering(0.25_m, 0.4_rad);
  LimelightResults results = Results(
      {1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1), Fiducial(2, true, 0.1)});
  results.avgTagDistance = 8_m;

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(estimate.IsValid());
  CHECK(estimate.stdDevs[0] == Catch::Approx(0.25).margin(kEpsilon));
  CHECK(estimate.stdDevs[1] == Catch::Approx(0.25).margin(kEpsilon));
  CHECK(estimate.stdDevs[2] == Catch::Approx(0.4).margin(kEpsilon));
}

TEST_CASE(
    "LimelightPoseEstimateTest.HeadingStandardDeviationFloorsAtTheMinimum",
    "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config =
      PoseEstimateConfig::NoFiltering(0.25_m, 0.001_rad);
  LimelightResults results =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(estimate.stdDevs[2] ==
        Catch::Approx(PoseEstimateConfig::MIN_THETA_STD_DEV.value())
            .margin(kEpsilon));
}

TEST_CASE("LimelightPoseEstimateTest.InfiniteBoundsClamp",
          "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config =
      PoseEstimateConfig{}
          .WithMaxSingleTagAmbiguity(std::numeric_limits<double>::infinity())
          .WithMinAvgTagArea(std::numeric_limits<double>::infinity())
          .WithStdDevXY(
              wpi::units::meter_t{std::numeric_limits<double>::infinity()})
          .WithStdDevTheta(
              wpi::units::radian_t{std::numeric_limits<double>::infinity()});
  LimelightResults results =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.8)});

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK_FALSE(Has(estimate, PoseEstimateConfig::REJECT_AMBIGUITY));
  CHECK(Has(estimate, PoseEstimateConfig::REJECT_TAG_AREA));
  CHECK(estimate.stdDevs[0] >= PoseEstimateConfig::UNTRUSTED_XY.value());
  CHECK(estimate.stdDevs[1] >= PoseEstimateConfig::UNTRUSTED_XY.value());
  CHECK(estimate.stdDevs[2] >= PoseEstimateConfig::UNTRUSTED_THETA.value());
}

TEST_CASE(
    "LimelightPoseEstimateTest."
    "PoseTypeSelectsTheMatchingArrayAndReportedStandardDeviations",
    "[LimelightPoseEstimateTest]") {
  LimelightResults results = Limelight::Decode(
      msgpack_fixture::Encode(msgpack_fixture::MakeMap({
          {"botpose_wpiblue", msgpack_fixture::Doubles({1, 0, 0, 0, 0, 0})},
          {"botpose_wpired", msgpack_fixture::Doubles({2, 0, 0, 0, 0, 0})},
          {"botpose", msgpack_fixture::Doubles({5, 0, 0, 0, 0, 0})},
          {"botpose_orb_wpiblue", msgpack_fixture::Doubles({3, 0, 0, 0, 0, 0})},
          {"botpose_orb_wpired", msgpack_fixture::Doubles({4, 0, 0, 0, 0, 0})},
          {"botpose_orb", msgpack_fixture::Doubles({6, 0, 0, 0, 0, 0})},
          {"stdev_mt1", msgpack_fixture::Doubles({1, 1, 1, 1, 1, 1})},
          {"stdev_mt2", msgpack_fixture::Doubles({2, 2, 2, 2, 2, 2})},
      })),
      static_cast<int64_t>(100 * wpi::limelight::NT_TICKS_PER_SECOND));
  results.captureLatency = 5_ms;
  results.targetingLatency = 15_ms;
  results.reportedTagCount = 1;
  results.avgTagDistance = 4_m;
  results.avgTagAreaPercent = 2;
  results.fiducialTargets = {Fiducial(1, true, 0.1)};

  Limelight camera = Camera();
  PoseEstimate mt1Blue =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE, results);
  PoseEstimate mt1Red =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIRED, results);
  PoseEstimate mt1Centered =
      camera.GetPoseEstimate(PoseEstimateType::MT1_CENTERED, results);
  PoseEstimate mt2Blue =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);
  PoseEstimate mt2Red =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIRED, results);
  PoseEstimate mt2Centered =
      camera.GetPoseEstimate(PoseEstimateType::MT2_CENTERED, results);

  CHECK(mt1Blue.pose.X().value() == Catch::Approx(1).margin(kEpsilon));
  CHECK(mt1Red.pose.X().value() == Catch::Approx(2).margin(kEpsilon));
  CHECK(mt1Centered.pose.X().value() == Catch::Approx(5).margin(kEpsilon));
  CHECK(mt2Blue.pose.X().value() == Catch::Approx(3).margin(kEpsilon));
  CHECK(mt2Red.pose.X().value() == Catch::Approx(4).margin(kEpsilon));
  CHECK(mt2Centered.pose.X().value() == Catch::Approx(6).margin(kEpsilon));
  CHECK_FALSE(mt1Centered.IsMT2());
  CHECK(mt2Centered.IsMT2());
  CHECK(results.stdDevsMT1 == mt1Blue.reportedStdDevs);
  CHECK(results.stdDevsMT1 == mt1Centered.reportedStdDevs);
  CHECK(results.stdDevsMT2 == mt2Blue.reportedStdDevs);
  CHECK(results.stdDevsMT2 == mt2Centered.reportedStdDevs);
  CHECK(results.GetRobotPose(PoseEstimateType::MT1_CENTERED).X().value() ==
        Catch::Approx(5).margin(kEpsilon));
  CHECK(results.GetRobotPose(PoseEstimateType::MT2_CENTERED).X().value() ==
        Catch::Approx(6).margin(kEpsilon));
  CHECK(results.GetRobotPose(static_cast<PoseEstimateType>(99)) ==
        wpi::math::Pose3d{});
}

TEST_CASE(
    "LimelightPoseEstimateTest."
    "UntrustedHeadingStaysUntrustedRegardlessOfDistanceAndTagCount",
    "[LimelightPoseEstimateTest]") {
  LimelightResults results = Results(
      {1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1), Fiducial(2, true, 0.1),
                           Fiducial(3, true, 0.1), Fiducial(4, true, 0.1)});
  results.avgTagDistance = 0.25_m;

  Limelight camera = Camera();
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(estimate.IsValid());
  CHECK(estimate.stdDevs[2] ==
        Catch::Approx(PoseEstimateConfig::UNTRUSTED_THETA.value())
            .margin(kEpsilon));

  camera.WithPoseEstimateConfigMT2(
      PoseEstimateConfig::DefaultMT2()
          .WithStdDevXY(PoseEstimateConfig::UNTRUSTED_XY)
          .WithStdDevDistanceScaling(10)
          .WithStdDevTagCountDivision(10));
  PoseEstimate untrustedXY =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);
  CHECK(untrustedXY.IsValid());
  CHECK(
      untrustedXY.stdDevs[0] ==
      Catch::Approx(PoseEstimateConfig::UNTRUSTED_XY.value()).margin(kEpsilon));
  CHECK(
      untrustedXY.stdDevs[1] ==
      Catch::Approx(PoseEstimateConfig::UNTRUSTED_XY.value()).margin(kEpsilon));
}

TEST_CASE(
    "LimelightPoseEstimateTest.NanAmbiguityAreaAndNegativeLatencyAreRejected",
    "[LimelightPoseEstimateTest]") {
  constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
  PoseEstimateConfig config =
      PoseEstimateConfig::DefaultMT1().WithMinAvgTagArea(0.5);
  LimelightResults nanAmbig =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, kNaN)});
  nanAmbig.avgTagDistance = 2_m;
  LimelightResults nanArea =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});
  nanArea.avgTagDistance = 2_m;
  nanArea.avgTagAreaPercent = kNaN;
  LimelightResults negLatency =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});
  negLatency.avgTagDistance = 2_m;
  negLatency.captureLatency = -5_ms;

  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT1(config);
  PoseEstimate ambigEst =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE, nanAmbig);
  PoseEstimate areaEst =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE, nanArea);
  PoseEstimate latEst =
      camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE, negLatency);

  CHECK(Has(ambigEst, PoseEstimateConfig::REJECT_AMBIGUITY));
  CHECK(Has(ambigEst, PoseEstimateConfig::REJECT_NONFINITE));
  CHECK(Has(areaEst, PoseEstimateConfig::REJECT_TAG_AREA));
  CHECK(Has(areaEst, PoseEstimateConfig::REJECT_NONFINITE));
  CHECK(Has(latEst, PoseEstimateConfig::REJECT_NO_TIMESTAMP));
}

TEST_CASE(
    "LimelightPoseEstimateTest.WithMethodsReturnCopiesWithoutMutatingBase",
    "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig base = PoseEstimateConfig::NoFiltering(0.25_m, 0.4_rad);
  PoseEstimateConfig branched =
      base.WithStdDevXY(0.9_m).WithStdDevTheta(0.8_rad);
  LimelightResults results =
      Results({1, 2, 0, 0, 0, 0}, {Fiducial(1, true, 0.1)});

  Limelight baseCam = Camera();
  baseCam.WithPoseEstimateConfigMT2(base);
  Limelight branchedCam = Camera();
  branchedCam.WithPoseEstimateConfigMT2(branched);

  PoseEstimate baseEst =
      baseCam.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);
  PoseEstimate branchedEst =
      branchedCam.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);

  CHECK(baseEst.stdDevs[0] == Catch::Approx(0.25).margin(kEpsilon));
  CHECK(baseEst.stdDevs[2] == Catch::Approx(0.4).margin(kEpsilon));
  CHECK(branchedEst.stdDevs[0] == Catch::Approx(0.9).margin(kEpsilon));
  CHECK(branchedEst.stdDevs[2] == Catch::Approx(0.8).margin(kEpsilon));
}

TEST_CASE("LimelightPoseEstimateTest.CenteredFieldBoundsCenterAroundOrigin",
          "[LimelightPoseEstimateTest]") {
  PoseEstimateConfig config =
      PoseEstimateConfig{}.WithFieldBounds(16_m, 8_m).WithFieldBoundsMargin(
          0_m);
  Limelight camera = Camera();
  camera.WithPoseEstimateConfigMT2(config);

  LimelightResults inside = Limelight::Decode(
      msgpack_fixture::Encode(msgpack_fixture::MakeMap({
          {"botpose_orb", msgpack_fixture::Doubles({-7.5, -3.5, 0, 0, 0, 0})},
      })),
      static_cast<int64_t>(100 * wpi::limelight::NT_TICKS_PER_SECOND));
  inside.captureLatency = 5_ms;
  inside.targetingLatency = 15_ms;
  inside.reportedTagCount = 1;
  inside.avgTagDistance = 4_m;
  inside.avgTagAreaPercent = 2;
  inside.fiducialTargets = {Fiducial(1, true, 0.1)};

  LimelightResults outside = Limelight::Decode(
      msgpack_fixture::Encode(msgpack_fixture::MakeMap({
          {"botpose_orb", msgpack_fixture::Doubles({8.5, 0, 0, 0, 0, 0})},
      })),
      static_cast<int64_t>(100 * wpi::limelight::NT_TICKS_PER_SECOND));
  outside.captureLatency = 5_ms;
  outside.targetingLatency = 15_ms;
  outside.reportedTagCount = 1;
  outside.avgTagDistance = 4_m;
  outside.avgTagAreaPercent = 2;
  outside.fiducialTargets = {Fiducial(1, true, 0.1)};

  CHECK(
      camera.GetPoseEstimate(PoseEstimateType::MT2_CENTERED, inside).IsValid());
  CHECK(Has(camera.GetPoseEstimate(PoseEstimateType::MT2_CENTERED, outside),
            PoseEstimateConfig::REJECT_FIELD_BOUNDS));
}
