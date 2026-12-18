// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/sim/LimelightSim.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <wpi/backend/NetworkTablesTelemetryBackend.hpp>
#include <wpi/math/geometry/Pose2d.hpp>
#include <wpi/math/geometry/Pose3d.hpp>
#include <wpi/math/geometry/Rotation2d.hpp>
#include <wpi/math/geometry/Rotation3d.hpp>
#include <wpi/math/geometry/Translation3d.hpp>
#include <wpi/nt/NetworkTable.hpp>
#include <wpi/nt/NetworkTableInstance.hpp>
#include <wpi/nt/StructArrayTopic.hpp>
#include <wpi/nt/StructTopic.hpp>
#include <wpi/simulation/SimHooks.hpp>
#include <wpi/telemetry/TelemetryRegistry.hpp>

#include "wpi/drivers/vision/limelight/FieldMap.hpp"
#include "wpi/drivers/vision/limelight/IMUMode.hpp"
#include "wpi/drivers/vision/limelight/Limelight.hpp"
#include "wpi/drivers/vision/limelight/LimelightResults.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfiguration.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfigurationOverrideState.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimate.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateType.hpp"
#include "wpi/drivers/vision/limelight/SharedMapState.hpp"
#include "wpi/drivers/vision/limelight/Status.hpp"
#include "wpi/drivers/vision/limelight/sim/LimelightHardware.hpp"

using wpi::limelight::FieldMap;
using wpi::limelight::IMUMode;
using wpi::limelight::Limelight;
using wpi::limelight::LimelightResults;
using wpi::limelight::PipelineConfiguration;
using wpi::limelight::PipelineConfigurationOverrideState;
using wpi::limelight::PoseEstimate;
using wpi::limelight::PoseEstimateType;
using wpi::limelight::SharedMapState;
using wpi::limelight::Status;
using wpi::limelight::sim::LimelightHardware;
using wpi::limelight::sim::LimelightSim;
using namespace wpi::units::literals;

namespace {

constexpr double kEps = 1e-6;
constexpr double kDegToRad = std::numbers::pi / 180.0;
constexpr double kRadToDeg = 180.0 / std::numbers::pi;

std::atomic<int> gSimCameraNumber{0};

std::string SimCameraName() {
  return "sim-test-" + std::to_string(++gSimCameraNumber);
}

// A 16 x 8 m field. Tag 1 sits 2 m ahead of field center at 0.5 m height,
// facing the center. Tag 2 sits 3 m behind the center facing away, so a camera
// at the center never sees it.
constexpr std::string_view kFieldMap =
    R"({"fiducials":[)"
    R"({"family":"apriltag3_36h11_classic","id":1,"size":165.1,)"
    R"("transform":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],"unique":true},)"
    R"({"family":"apriltag3_36h11_classic","id":2,"size":165.1,)"
    R"("transform":[1,0,0,-3, 0,1,0,0, 0,0,1,0.5, 0,0,0,1],"unique":true}],)"
    R"("type":"frc","fieldlength":16.0,"fieldwidth":8.0})";

const wpi::math::Pose2d kRobotAtCenter{8.0_m, 4.0_m, wpi::math::Rotation2d{}};
const wpi::math::Pose3d kCameraPose{0.0_m, 0.0_m, 0.5_m,
                                    wpi::math::Rotation3d{}};

class LimelightSimFixture {
 public:
  LimelightSimFixture() {
    wpi::sim::PauseTiming();
    wpi::sim::StepTiming(100_ms);
  }

  ~LimelightSimFixture() { wpi::sim::ResumeTiming(); }
};

void StepFrame() {
  wpi::sim::StepTiming(20_ms);
}

std::string ReplaceOnce(std::string text, std::string_view from,
                        std::string_view to) {
  size_t pos = text.find(from);
  REQUIRE(pos != std::string::npos);
  text.replace(pos, from.size(), to);
  return text;
}

}  // namespace

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.SimulatedFramesDecodeThroughTheLibrary",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithCaptureLatency(5_ms, 5_ms)
      .WithTargetingLatency(15_ms, 15_ms)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  Limelight::SetSharedRobotOrientation(30_deg);
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();

  const LimelightResults& results = camera.GetLatestResults();
  PoseEstimate mt1 = camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE);
  PoseEstimate mt2 = camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE);

  CHECK(camera.GetStatus() == Status::OK);
  CHECK(results.HasTarget());
  CHECK(results.error.empty());
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  REQUIRE(results.fiducialTargets.size() == 1u);
  CHECK(results.fiducialTargets[0].fiducialId == 1);
  CHECK(results.fiducialTargets[0].fielded);
  CHECK(results.tx.value() == Catch::Approx(0.0).margin(1e-9));
  CHECK(results.ty.value() == Catch::Approx(0.0).margin(1e-9));
  CHECK(results.targetDistance.value() == Catch::Approx(2.0).margin(kEps));
  CHECK(results.captureLatency.value() == Catch::Approx(5.0).margin(kEps));
  CHECK(results.targetingLatency.value() == Catch::Approx(15.0).margin(kEps));
  CHECK(results.pipelineType == "pipe_fiducial");
  CHECK(results.hardwareType ==
        LimelightHardware::LIMELIGHT_4.GetHardwareType());
  CHECK_FALSE(results.intrinsics.customCalibration);
  CHECK(results.intrinsics.resolutionWidthPixels ==
        Catch::Approx(1280.0).margin(kEps));

  CHECK(mt1.IsValid());
  CHECK(mt1.pose.X().value() == Catch::Approx(8.0).margin(kEps));
  CHECK(mt1.pose.Y().value() == Catch::Approx(4.0).margin(kEps));
  CHECK(mt1.pose.Rotation().Degrees().value() ==
        Catch::Approx(0.0).margin(kEps));
  CHECK(mt1.fieldedTagCount == 1);
  CHECK(mt1.avgTagDistance.value() == Catch::Approx(2.0).margin(kEps));

  CHECK(mt2.IsValid());
  CHECK(mt2.pose.X().value() ==
        Catch::Approx(10.0 - 2.0 * std::cos(30.0 * kDegToRad)).margin(kEps));
  CHECK(mt2.pose.Y().value() ==
        Catch::Approx(4.0 - 2.0 * std::sin(30.0 * kDegToRad)).margin(kEps));
  CHECK(mt2.pose.Rotation().Degrees().value() ==
        Catch::Approx(30.0).margin(kEps));
  CHECK(mt2.timestamp.value() ==
        Catch::Approx(results.receiveTimestamp.value() - 0.020).margin(1e-9));

  Limelight::SetSharedRobotOrientation(0_deg);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.SimHooksTimingControlsFrameRateAndStaleness",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.ReadResultsQueue().size() == 1u);
  CHECK(camera.GetStatus() == Status::OK);

  wpi::sim::StepTiming(4_ms);
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.ReadResultsQueue().empty());

  wpi::sim::StepTiming(5_ms);
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.ReadResultsQueue().size() == 1u);

  wpi::sim::StepTiming(300_ms);
  CHECK(camera.GetStatus() == Status::STALE);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.RedOriginMirrorsTheBluePose",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();

  PoseEstimate red = camera.GetPoseEstimate(PoseEstimateType::MT1_WPIRED);
  CHECK(red.IsValid());
  CHECK(red.pose.X().value() == Catch::Approx(8.0).margin(kEps));
  CHECK(red.pose.Y().value() == Catch::Approx(4.0).margin(kEps));
  CHECK(std::abs(red.pose.Rotation().Degrees().value()) ==
        Catch::Approx(180.0).margin(kEps));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.NonAprilTagPipelinePublishesEmptyFrames",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_3G};
  sim.WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose)
      .WithPipeline(3, PipelineConfiguration::FromString(
                           R"({"pipeline_type":"pipe_neuraldetector"})"));
  camera.SetPipelineIndex(3);
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();

  const LimelightResults& results = camera.GetLatestResults();
  PoseEstimate estimate = camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE);
  CHECK(camera.GetStatus() == Status::OK);
  CHECK_FALSE(results.HasTarget());
  CHECK(results.pipelineType == "pipe_neuraldetector");
  CHECK(results.pipelineIndex == 3);
  CHECK(results.fiducialTargets.empty());
  CHECK(results.GetRobotPose(PoseEstimateType::MT2_WPIBLUE) ==
        wpi::math::Pose3d{});
  CHECK_FALSE(estimate.IsValid());
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.IdFilterOverrideAndCropHideTags",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  std::array<int, 1> onlyTwo{2};
  camera.SetFiducialIdFiltersOverride(onlyTwo);
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().empty());

  camera.ClearFiducialIdFiltersOverride();
  camera.SetCropWindowOverride(0.5, 1.0, -1.0, 1.0);
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().empty());

  camera.ClearCropWindowOverride();
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.CodePipelineOverrideBeatsTheIndexMapping",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  camera.SetPipelineConfigurationOverride(PipelineConfiguration::FromString(
      R"({"pipeline_type":"pipe_fiducial","fiducial_idfilters":[2]})"));
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();

  CHECK(sim.GetVisibleTagIds().empty());
  CHECK(camera.GetLatestResults().pipelineConfigurationOverrideActive);

  camera.SetUsePipelineConfigurationOverride(false);
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.SharedMapFromNetworkTablesFeedsTheSim",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithPixelNoise(0.0).WithCameraPose(kCameraPose);

  Limelight::SetSharedMap(FieldMap::FromString(kFieldMap));
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  CHECK(camera.GetLatestResults().sharedMapActive);
  Limelight::ClearSharedMap();
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.ThrottleLowersTheFrameRate",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithFieldMap(FieldMap::FromString(kFieldMap)).WithCameraPose(kCameraPose);

  camera.SetThrottle(1000);
  for (int i = 0; i < 5; ++i) {
    sim.Update(kRobotAtCenter);
    StepFrame();
  }
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(camera.ReadResultsQueue().size() == 1u);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.DisconnectionsStopFramesUntilReconnect",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithFieldMap(FieldMap::FromString(kFieldMap)).WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(camera.ReadResultsQueue().size() == 1u);

  sim.SetConnected(false);
  StepFrame();
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(camera.ReadResultsQueue().empty());

  sim.SetConnected(true);
  StepFrame();
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(camera.ReadResultsQueue().size() == 1u);

  sim.WithDisconnections(1e12_Hz, 10_s);
  for (int i = 0; i < 5; ++i) {
    StepFrame();
    sim.Update(kRobotAtCenter);
  }
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(camera.ReadResultsQueue().empty());

  sim.WithDisconnections(0_Hz, 0_s);
  sim.SetConnected(true);
  StepFrame();
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(camera.ReadResultsQueue().size() == 1u);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.ParsersRejectMalformedFilesGracefully",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  wpi::telemetry::TelemetryRegistry::Reset();
  wpi::telemetry::TelemetryRegistry::RegisterBackend(
      "", std::make_shared<wpi::backend::NetworkTablesTelemetryBackend>(
              nt, "/Telemetry"));
  struct ResetGuard {
    ~ResetGuard() { wpi::telemetry::TelemetryRegistry::Reset(); }
  } resetGuard;
  auto table = nt.GetTable(name);
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  // Malformed codepipeline JSON reports parseError and falls back to default.
  table->GetEntry("codepipeline_set").SetString("not json");
  table->GetEntry("codepipeline_enable_set").SetInteger(1);
  nt.FlushLocal();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults parseErr = camera.GetLatestResults();
  CHECK(parseErr.pipelineConfigurationOverrideState ==
        PipelineConfigurationOverrideState::PARSE_ERROR);
  CHECK(parseErr.pipelineType == "pipe_fiducial");
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});

  // Empty JSON pipeline defaults to pipe_color and sees no AprilTags.
  table->GetEntry("codepipeline_enable_set").SetInteger(0);
  sim.WithPipeline(0, PipelineConfiguration::FromString("{}"));
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().pipelineType == "pipe_color");
  CHECK(sim.GetVisibleTagIds().empty());

  // Field map tags are parsed and exposed via telemetry.
  sim.LogTelemetry();
  nt.FlushLocal();
  auto viz = nt.GetTable("/Telemetry/limelight_sim/" + name);
  auto sub =
      viz->GetStructArrayTopic<wpi::math::Pose3d>("mapTags").Subscribe({});
  auto mapTags = sub.Get();
  REQUIRE(mapTags.size() == 2u);
  CHECK(mapTags[0].X().value() == Catch::Approx(10.0).margin(kEps));
  CHECK(mapTags[0].Y().value() == Catch::Approx(4.0).margin(kEps));
  CHECK(std::abs(mapTags[0].Rotation().Z().value() * kRadToDeg) ==
        Catch::Approx(180.0).margin(kEps));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.TagWithACornerBehindTheCameraIsSkipped",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  wpi::telemetry::TelemetryRegistry::Reset();
  wpi::telemetry::TelemetryRegistry::RegisterBackend(
      "", std::make_shared<wpi::backend::NetworkTablesTelemetryBackend>(
              nt, "/Telemetry"));
  struct ResetGuard {
    ~ResetGuard() { wpi::telemetry::TelemetryRegistry::Reset(); }
  } resetGuard;
  std::string map = ReplaceOnce(
      std::string{kFieldMap}, "\"unique\":true}],",
      R"("unique":true},{"family":"apriltag3_36h11_classic","id":5,"size":165.1,)"
      R"("transform":[-0.5,-0.8660254,0,0.06, 0.8660254,-0.5,0,0, 0,0,1,0.5, 0,0,0,1],)"
      R"("unique":true}],)");
  LimelightSim sim{name, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithFieldMap(FieldMap::FromString(map))
      .WithCameraPose(kCameraPose);
  sim.Update(kRobotAtCenter);
  sim.LogTelemetry();
  nt.FlushLocal();
  auto mapIds = nt.GetTable("/Telemetry/limelight_sim/" + name)
                    ->GetEntry("mapTagIds")
                    .GetIntegerArray({});
  CHECK(mapIds == std::vector<int64_t>{1, 2, 5});
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.CropOverrideAndKeystoneCutTheCorners",
                 "[LimelightSimTest]") {
  std::string raisedTag =
      ReplaceOnce(std::string{kFieldMap},
                  "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1]",
                  "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.9, 0,0,0,1]");
  wpi::math::Pose3d yawedLeft{0_m, 0_m, 0.5_m,
                              wpi::math::Rotation3d{0_deg, 0_deg, 35_deg}};
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(raisedTag))
      .WithCameraPose(yawedLeft);

  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().size() == 1u);

  std::array<double, 4> zeros{0, 0, 0, 0};
  nt.GetTable(name)->GetEntry("crop").SetDoubleArray(zeros);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().size() == 1u);

  camera.SetCropWindowOverride(0, -1, -1, 1);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().empty());
  camera.ClearCropWindowOverride();
  nt.FlushLocal();

  camera.SetKeystoneOverride(0.95, 0);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().empty());

  camera.SetKeystoneOverride(-0.95, 0);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().size() == 1u);
}

TEST_CASE_METHOD(LimelightSimFixture, "LimelightSimTest.CrosshairShiftsTxAndTy",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.WithPipeline(
      0,
      PipelineConfiguration::FromString(
          R"({"pipeline_type":"pipe_fiducial","cross_a_x":0.5,"cross_a_y":0.25})"));
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults single = camera.GetLatestResults();
  CHECK(single.txNoCrosshair.value() == Catch::Approx(0.0).margin(1e-6));
  CHECK(single.tx.value() < -15.0);
  CHECK(single.ty.value() < single.tyNoCrosshair.value() - 5.0);

  sim.WithPipeline(
      0,
      PipelineConfiguration::FromString(
          R"({"pipeline_type":"pipe_fiducial","cross_a_x":-0.5,"cross_a_y":-0.25})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults opposite = camera.GetLatestResults();
  CHECK(opposite.tx.value() > 15.0);
  CHECK(opposite.ty.value() > opposite.tyNoCrosshair.value() + 5.0);

  sim.WithPipeline(
      0,
      PipelineConfiguration::FromString(
          R"({"pipeline_type":"pipe_fiducial","calibration_type":1,"cross_a_x":0.5,"cross_a_a":1.0,"cross_b_x":-0.5,"cross_b_a":0.0})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults dual = camera.GetLatestResults();
  double fraction = 1.0 - dual.targetAreaPercent / 100.0;
  CHECK(fraction > 0.99);
  CHECK(fraction < 1.0);
  CHECK(dual.tx.value() > 14.0);
  CHECK(dual.tx.value() < opposite.tx.value());
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.CornersRideAlongOnlyWhenEnabled",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  REQUIRE(camera.GetLatestResults().fiducialTargets.size() == 1u);
  CHECK(camera.GetLatestResults().fiducialTargets[0].corners.empty());

  sim.WithPipeline(
      0, PipelineConfiguration::FromString(
             R"({"pipeline_type":"pipe_fiducial","send_corners":1})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults withCorners = camera.GetLatestResults();
  const auto& corners = withCorners.fiducialTargets[0].corners;
  REQUIRE(corners.size() == 4u);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.PresetWithoutAnImuReportsZeroYaw",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  std::string withDrawing =
      ReplaceOnce(std::string{kFieldMap}, "\"type\":\"frc\",",
                  "\"type\":\"frc\",\"pngBase64\":\"abc\",");

  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_3A};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(withDrawing))
      .WithCameraPose(kCameraPose);
  sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{10_deg}});
  nt.FlushLocal();
  const LimelightResults& results = camera.GetLatestResults();
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  CHECK(results.imu.yaw.value() == Catch::Approx(0.0).margin(kEps));
  CHECK(results.intrinsics.resolutionHeightPixels ==
        Catch::Approx(960.0).margin(kEps));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.VisualizationPublishesTheMapAndTheIds",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  wpi::telemetry::TelemetryRegistry::Reset();
  wpi::telemetry::TelemetryRegistry::RegisterBackend(
      "", std::make_shared<wpi::backend::NetworkTablesTelemetryBackend>(
              nt, "/Telemetry"));
  struct ResetGuard {
    ~ResetGuard() { wpi::telemetry::TelemetryRegistry::Reset(); }
  } resetGuard;
  auto viz = nt.GetTable("/Telemetry/limelight_sim/" + name);
  LimelightSim sim{name, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK_FALSE(viz->GetTopic("visibleTagIds").Exists());

  sim.LogTelemetry();
  nt.FlushLocal();
  auto sub =
      viz->GetStructArrayTopic<wpi::math::Pose3d>("mapTags").Subscribe({});
  auto mapTags = sub.Get();
  auto mapIds = viz->GetEntry("mapTagIds").GetIntegerArray({});
  auto visibleIds = viz->GetEntry("visibleTagIds").GetIntegerArray({});
  REQUIRE(mapTags.size() == 2u);
  CHECK(mapIds == std::vector<int64_t>{1, 2});
  CHECK(mapTags[0].X().value() == Catch::Approx(10.0).margin(kEps));
  CHECK(mapTags[0].Y().value() == Catch::Approx(4.0).margin(kEps));
  CHECK(visibleIds == std::vector<int64_t>{1});

  std::string customPath = "sim_custom/" + name;
  sim.WithTelemetryPath(customPath);
  sim.LogTelemetry();
  nt.FlushLocal();
  CHECK(nt.GetTable("/Telemetry/" + customPath)
            ->GetEntry("visibleTagIds")
            .GetIntegerArray({}) == std::vector<int64_t>{1});
  CHECK_THROWS_AS(sim.WithTelemetryPath(""), std::invalid_argument);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.LibraryTelemetryPlacesTheCameraOnTheField",
                 "[LimelightSimTest]") {
  std::string twoTags = ReplaceOnce(
      std::string{kFieldMap}, "\"unique\":true}],",
      R"("unique":true},{"family":"apriltag3_36h11_classic","id":3,"size":165.1,)"
      R"("transform":[-1,0,0,4, 0,-1,0,0.5, 0,0,1,0.5, 0,0,0,1],"unique":true}],)");
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  wpi::telemetry::TelemetryRegistry::Reset();
  wpi::telemetry::TelemetryRegistry::RegisterBackend(
      "", std::make_shared<wpi::backend::NetworkTablesTelemetryBackend>(
              nt, "/Telemetry"));
  struct ResetGuard {
    ~ResetGuard() { wpi::telemetry::TelemetryRegistry::Reset(); }
  } resetGuard;
  auto telemetry = nt.GetTable("/Telemetry/limelight/" + name);
  Limelight camera{name, kCameraPose};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1).WithPixelNoise(0.0).WithFieldMap(
      FieldMap::FromString(twoTags));

  nt.FlushLocal();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  PoseEstimate estimate = camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE);
  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK(estimate.IsValid());
  auto sub =
      telemetry->GetSubTable("MT1_WPIBLUE")
          ->GetStructArrayTopic<wpi::math::Pose3d>("cameraPose_fieldspace")
          .Subscribe({});
  auto cameraField = sub.Get();
  REQUIRE(cameraField.size() == 1u);
  CHECK(cameraField[0].X().value() == Catch::Approx(8.0).margin(kEps));
  CHECK(cameraField[0].Y().value() == Catch::Approx(4.0).margin(kEps));
  CHECK(cameraField[0].Z().value() == Catch::Approx(0.5).margin(kEps));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.BasicTargetingKeysPublishBesideEnvelope",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  auto table = nt.GetTable(name);
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(table->GetEntry("tx").Exists());
  CHECK(table->GetEntry("ty").Exists());
  CHECK(table->GetEntry("getcodepipeline_enabled").GetInteger(-1) == 0);
  auto payloads = table->GetEntry("payloads").GetDoubleArray({});
  REQUIRE(payloads.size() == 2u);
  CHECK(payloads[1] > 100.0);
  CHECK_FALSE(table->GetEntry("tv").Exists());
  CHECK_FALSE(table->GetEntry("botpose_wpiblue").Exists());
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.SortModeAndPriorityIdChooseThePrimaryTarget",
                 "[LimelightSimTest]") {
  std::string twoTags = ReplaceOnce(
      std::string{kFieldMap}, "\"unique\":true}],",
      R"("unique":true},{"family":"apriltag3_36h11_classic","id":3,"size":165.1,)"
      R"("transform":[-1,0,0,4, 0,-1,0,0.5, 0,0,1,0.5, 0,0,0,1],"unique":true}],)");
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(twoTags))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults largest = camera.GetLatestResults();
  REQUIRE(largest.fiducialTargets.size() == 2u);
  CHECK(largest.fiducialTargets[0].fiducialId == 1);
  CHECK(largest.tx.value() == Catch::Approx(0.0).margin(kEps));

  sim.WithPipeline(
      0, PipelineConfiguration::FromString(
             R"({"pipeline_type":"pipe_fiducial","contour_sort_final":1})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults smallest = camera.GetLatestResults();
  CHECK(smallest.fiducialTargets[0].fiducialId == 3);
  CHECK(smallest.tx.value() ==
        Catch::Approx(-std::atan2(0.5, 4.0) * kRadToDeg).margin(kEps));
  CHECK(smallest.targetDistance.value() ==
        Catch::Approx(std::hypot(4.0, 0.5)).margin(kEps));

  sim.WithPipeline(
      0, PipelineConfiguration::FromString(
             R"({"pipeline_type":"pipe_fiducial","contour_sort_final":4})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().fiducialTargets[0].fiducialId == 1);

  camera.SetPriorityTagIdOverride(3);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().fiducialTargets[0].fiducialId == 3);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.PointOfInterestPrecedence",
                 "[LimelightSimTest]") {
  std::string mapWithPoi = ReplaceOnce(
      std::string{kFieldMap},
      "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],\"unique\":true}",
      "\"transform\":[-1,0,0,2, 0,-1,0,0, 0,0,1,0.5, 0,0,0,1],\"unique\":true,"
      "\"poi\":[0,0.5,0]}");
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(mapWithPoi))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().tx.value() ==
        Catch::Approx(0.0).margin(kEps));
  CHECK(camera.GetLatestResults().targetDistance.value() ==
        Catch::Approx(2.0).margin(kEps));

  sim.WithPipeline(
      0, PipelineConfiguration::FromString(
             R"({"pipeline_type":"pipe_fiducial","use_fmap_poi":1})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().tx.value() ==
        Catch::Approx(std::atan2(0.5, 2.0) * kRadToDeg).margin(kEps));
  CHECK(camera.GetLatestResults().targetDistance.value() ==
        Catch::Approx(std::hypot(2.0, 0.5)).margin(kEps));

  camera.SetFiducial3DOffsetOverride(0_m, -0.5_m, 0_m);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().tx.value() ==
        Catch::Approx(-std::atan2(0.5, 2.0) * kRadToDeg).margin(kEps));

  sim.WithPipeline(
      0,
      PipelineConfiguration::FromString(
          R"({"pipeline_type":"pipe_fiducial","tsf":0,"tss":0,"tsu":0.25})"));
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().tx.value() ==
        Catch::Approx(0.0).margin(kEps));
  CHECK(camera.GetLatestResults().ty.value() ==
        Catch::Approx(std::atan2(0.25, 2.0) * kRadToDeg).margin(kEps));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.AmbiguousTagSometimesReportsMirroredPose",
                 "[LimelightSimTest]") {
  constexpr std::string_view kFarTag =
      R"({"fiducials":[{"family":"apriltag3_36h11_classic","id":1,"size":165.1,)"
      R"("transform":[-0.984807753,0.173648178,0,6, -0.173648178,-0.984807753,0,0.6, 0,0,1,0.5, 0,0,0,1],)"
      R"("unique":true}],"type":"frc","fieldlength":16.0,"fieldwidth":8.0})";
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  int flipped = 0;
  int frames = 0;
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(5)
      .WithPixelNoise(3.0)
      .WithFieldMap(FieldMap::FromString(kFarTag))
      .WithCameraPose(kCameraPose);

  for (int i = 0; i < 200; ++i) {
    StepFrame();
    sim.Update(kRobotAtCenter);
    nt.FlushLocal();
    const LimelightResults& results = camera.GetLatestResults();
    if (results.fiducialTargets.size() != 1u) {
      continue;
    }
    ++frames;
    double yaw =
        results.fiducialTargets[0].targetPoseCameraSpace.Rotation().Z().value();
    if (std::sin(yaw) < 0.0) {
      ++flipped;
    }
  }
  CHECK(frames > 150);
  CHECK(flipped > 0);
  CHECK(flipped < frames);
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.StrongRadialDistortionDoesNotFoldPointsBack",
                 "[LimelightSimTest]") {
  double offAxisY = std::tan(60.0 * kDegToRad);
  std::string offAxisMap =
      R"({"fiducials":[{"family":"apriltag3_36h11_classic","id":1,"size":165.1,)"
      R"("transform":[-0.5,-0.8660254,0,1.0, 0.8660254,-0.5,0,)" +
      std::to_string(offAxisY) +
      R"(, 0,0,1,0.5, 0,0,0,1],"unique":true}],)"
      R"("type":"frc","fieldlength":16.0,"fieldwidth":8.0})";
  LimelightSim sim{SimCameraName(), LimelightHardware::LOGITECH_C310};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(offAxisMap))
      .WithCameraPose(kCameraPose);
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds().empty());
}

TEST_CASE("LimelightSimTest.HardwarePresetsAreCenteredAndSymmetric",
          "[LimelightSimTest]") {
  const std::array<const LimelightHardware*, 26> presets{
      &LimelightHardware::LIMELIGHT_3,
      &LimelightHardware::LIMELIGHT_3A,
      &LimelightHardware::LIMELIGHT_3G,
      &LimelightHardware::LIMELIGHT_4,
      &LimelightHardware::LIMELIGHT_2_PLUS,
      &LimelightHardware::ARDUCAM_OV9281_USB,
      &LimelightHardware::ARDUCAM_OV9782_GOBILDA_GLOBAL,
      &LimelightHardware::ARDUCAM_OV2311_USB,
      &LimelightHardware::INNOMAKER_OV9281_USB,
      &LimelightHardware::LOGITECH_C930,
      &LimelightHardware::LOGITECH_C270_720P_MODEL_B,
      &LimelightHardware::LOGITECH_C270_960P_MODEL_A,
      &LimelightHardware::LOGI_C270_HD_720P_MODEL_C,
      &LimelightHardware::LOGITECH_C310,
      &LimelightHardware::LOGITECH_C920,
      &LimelightHardware::LOGITECH_BRIO_101,
      &LimelightHardware::LOGITECH_BRIO_100,
      &LimelightHardware::NEXIGO_N60_FHD,
      &LimelightHardware::LOGITECH_C922_PRO_STREAM,
      &LimelightHardware::LOGITECH_1080P_PRO_STREAM,
      &LimelightHardware::WAVESHARE_OV9281_USB,
      &LimelightHardware::UC60_GOBILDA_ROLLING,
      &LimelightHardware::THRIFTYBOT_THRIFTYCAM,
      &LimelightHardware::THRIFTYBOT_THRIFTIESTCAM,
      &LimelightHardware::MICROSOFT_LIFECAM_HD_3000,
      &LimelightHardware::SONY_PS3_EYE};
  for (const LimelightHardware* hw : presets) {
    const auto& k = hw->GetCameraMatrix();
    const auto& d = hw->GetDistortion();
    CHECK(k[0] == Catch::Approx(k[4]).margin(kEps));
    CHECK(k[2] == Catch::Approx(0.5 * hw->GetWidthPixels() - 0.5).margin(kEps));
    CHECK(k[5] ==
          Catch::Approx(0.5 * hw->GetHeightPixels() - 0.5).margin(kEps));
    CHECK(d[2] == Catch::Approx(0.0).margin(kEps));
    CHECK(d[3] == Catch::Approx(0.0).margin(kEps));
  }
  CHECK_FALSE(LimelightHardware::LIMELIGHT_3G.HasIMU());
  CHECK(LimelightHardware::LIMELIGHT_4.HasIMU());
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.CustomHardwareBuildsFromFovOrCalibration",
                 "[LimelightSimTest]") {
  LimelightHardware pinhole{1280, 800, 80_deg, 90_Hz};
  CHECK(pinhole.GetLabel() == "Custom");
  CHECK(pinhole.GetWidthPixels() == 1280);
  CHECK(pinhole.GetHeightPixels() == 800);
  CHECK(pinhole.GetFrameRate().value() == Catch::Approx(90.0).margin(kEps));
  CHECK_FALSE(pinhole.HasIMU());

  std::array<double, 9> k{800.0, 0.0, 639.5, 0.0, 800.0, 399.5, 0.0, 0.0, 1.0};
  std::array<double, 5> d{0.1, -0.2, 0.0, 0.0, 0.05};
  LimelightHardware calibrated{1280, 800, 60_Hz, k, d, true, 99};
  CHECK(calibrated.GetCameraMatrix()[0] == Catch::Approx(800.0).margin(kEps));
  CHECK(calibrated.GetDistortion()[0] == Catch::Approx(0.1).margin(kEps));
  CHECK(calibrated.HasIMU());
  CHECK(calibrated.GetHardwareType() == 99);
  CHECK_THROWS_AS(LimelightHardware(0, 800, 80_deg, 60_Hz),
                  std::invalid_argument);
  CHECK_THROWS_AS(LimelightHardware(1280, 800, 180_deg, 60_Hz),
                  std::invalid_argument);

  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, pinhole};
  sim.WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);
  sim.Update(kRobotAtCenter);
  wpi::nt::NetworkTableInstance::GetDefault().FlushLocal();
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  CHECK(camera.GetLatestResults().intrinsics.hfov.value() ==
        Catch::Approx(80.0).margin(kEps));
}

TEST_CASE_METHOD(
    LimelightSimFixture,
    "LimelightSimTest.PriorityFilterOrientationAndSharedMapContracts",
    "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  camera.SetPriorityTagIdOverride(99);
  nt.FlushLocal();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults missingPriority = camera.GetLatestResults();
  CHECK(missingPriority.GetPrimaryTagId() == -1);
  CHECK(missingPriority.targetAreaPercent == Catch::Approx(0.0).margin(kEps));
  CHECK(missingPriority.fiducialTargets.size() == 1u);
  CHECK(camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE).IsValid());
  camera.ClearPriorityTagIdOverride();

  sim.WithPipeline(
      0, PipelineConfiguration::FromString(
             R"({"pipeline_type":"pipe_fiducial","fiducial_idfilters":[2]})"));
  std::array<int, 1> onlyOne{1};
  camera.SetFiducialIdFiltersOverride(onlyOne);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  camera.ClearFiducialIdFiltersOverride();
  sim.ClearPipeline(0);

  Limelight::SetSharedRobotOrientation(30_deg);
  camera.SetUseSharedOrientation(false);
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(wpi::units::degree_t{camera.GetLatestResults()
                                 .GetRobotPose(PoseEstimateType::MT2_WPIBLUE)
                                 .Rotation()
                                 .Z()}
            .value() == Catch::Approx(0.0).margin(kEps));
  camera.SetUseSharedOrientation(true);

  Limelight::SetSharedMap(FieldMap::FromString(kFieldMap));
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().sharedMapState == SharedMapState::ACTIVE);

  Limelight::ClearSharedMap();
  nt.FlushLocal();
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults cleared = camera.GetLatestResults();
  CHECK_FALSE(cleared.sharedMapActive);
  CHECK(cleared.sharedMapState == SharedMapState::OFF);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});

  Limelight::SetSharedRobotOrientation(0_deg);
  Limelight::ClearSharedMap();
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.FieldMapWithLargeEmbeddedPayloads",
                 "[LimelightSimTest]") {
  std::string mapWithPayloads =
      std::string{"{\"pngBase64\":\"data:image/png;base64,"} +
      std::string(70000, 'A') +
      "\",\"glbBase64\":\"data:model/gltf-binary;base64," +
      std::string(120000, 'A') +
      "\",\"fiducials\":[{\"family\":\"apriltag3_36h11_classic\",\"id\":1,"
      "\"size\":165.1,\"transform\":[-1,0,0,2,0,-1,0,0,0,0,1,0.5,0,0,0,1]}],"
      "\"type\":\"frc\",\"fieldlength\":16.541,\"fieldwidth\":8.069}";
  std::string name = SimCameraName();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(mapWithPayloads))
      .WithCameraPose(kCameraPose);
  sim.Update(kRobotAtCenter);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.CenteredOriginSupportsFlippedMaps",
                 "[LimelightSimTest]") {
  constexpr std::string_view kFlippedMap =
      "{\"fiducials\":[{\"family\":\"apriltag3_36h11_classic\",\"id\":1,"
      "\"size\":165.1,\"transform\":[1,0,0,-2,0,1,0,0,0,0,1,0.5,0,0,0,1],"
      "\"unique\":true}],\"type\":\"frc\",\"fieldlength\":16.0,"
      "\"fieldwidth\":8.0}";
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  wpi::telemetry::TelemetryRegistry::Reset();
  wpi::telemetry::TelemetryRegistry::RegisterBackend(
      "", std::make_shared<wpi::backend::NetworkTablesTelemetryBackend>(
              nt, "/Telemetry"));
  struct ResetGuard {
    ~ResetGuard() {
      Limelight::SetSharedRobotOrientation(0_deg);
      wpi::telemetry::TelemetryRegistry::Reset();
    }
  } resetGuard;
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithOrigin(LimelightSim::Origin::CENTERED)
      .WithPixelNoise(0.0)
      .WithFieldMap(FieldMap::FromString(kFlippedMap))
      .WithCameraPose(kCameraPose);

  Limelight::SetSharedRobotOrientation(180_deg);
  nt.FlushLocal();
  sim.Update(wpi::math::Pose2d{-0.5_m, 0.25_m, wpi::math::Rotation2d{180_deg}});
  sim.LogTelemetry();
  nt.FlushLocal();

  PoseEstimate mt1 = camera.GetPoseEstimate(PoseEstimateType::MT1_CENTERED);
  PoseEstimate mt2 = camera.GetPoseEstimate(PoseEstimateType::MT2_CENTERED);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  REQUIRE(mt1.IsValid());
  CHECK(mt1.pose.X().value() == Catch::Approx(-0.5).margin(kEps));
  CHECK(mt1.pose.Y().value() == Catch::Approx(0.25).margin(kEps));
  CHECK(std::abs(mt1.pose.Rotation().Degrees().value()) ==
        Catch::Approx(180.0).margin(kEps));
  REQUIRE(mt2.IsValid());
  CHECK(mt2.pose.X().value() == Catch::Approx(-0.5).margin(kEps));
  CHECK(mt2.pose.Y().value() == Catch::Approx(0.25).margin(kEps));

  auto viz = nt.GetTable("/Telemetry/limelight_sim/" + name);
  auto robotSub = viz->GetStructTopic<wpi::math::Pose2d>("robotPose")
                      .Subscribe(wpi::math::Pose2d{});
  auto mapSub =
      viz->GetStructArrayTopic<wpi::math::Pose3d>("mapTags").Subscribe({});
  wpi::math::Pose2d loggedRobot = robotSub.Get();
  std::vector<wpi::math::Pose3d> loggedMap = mapSub.Get();
  CHECK(loggedRobot.X().value() == Catch::Approx(-0.5).margin(kEps));
  CHECK(loggedRobot.Y().value() == Catch::Approx(0.25).margin(kEps));
  REQUIRE(loggedMap.size() == 1u);
  CHECK(loggedMap[0].X().value() == Catch::Approx(-2.0).margin(kEps));

  sim.WithOrigin(LimelightSim::Origin::WPIRED);
  StepFrame();
  sim.Update(wpi::math::Pose2d{8.5_m, 3.75_m, wpi::math::Rotation2d{0_deg}});
  sim.LogTelemetry();
  nt.FlushLocal();
  PoseEstimate redMt1 = camera.GetPoseEstimate(PoseEstimateType::MT1_WPIRED);
  CHECK(sim.GetVisibleTagIds() == std::vector<int>{1});
  REQUIRE(redMt1.IsValid());
  CHECK(redMt1.pose.X().value() == Catch::Approx(8.5).margin(kEps));
  CHECK(redMt1.pose.Y().value() == Catch::Approx(3.75).margin(kEps));
  std::vector<wpi::math::Pose3d> redMap = mapSub.Get();
  REQUIRE(redMap.size() == 1u);
  CHECK(redMap[0].X().value() == Catch::Approx(10.0).margin(kEps));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.OrientationInterpolatesAndLongLatency",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  struct ResetGuard {
    ~ResetGuard() { Limelight::SetSharedRobotOrientation(0_deg); }
  } resetGuard;
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithCaptureLatency(200_ms, 200_ms)
      .WithTargetingLatency(400_ms, 400_ms)
      .WithFrameRate(50_Hz)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  for (int step = 0; step <= 40; ++step) {
    if (step > 0) {
      StepFrame();
    }
    double t = step * 0.020;
    double x = 7.0 + t;
    double yawDeg = -10.0 + 25.0 * t;
    Limelight::SetSharedRobotOrientation(wpi::units::degree_t{yawDeg});
    nt.FlushLocal();
    sim.Update(
        wpi::math::Pose2d{wpi::units::meter_t{x}, 4.0_m,
                          wpi::math::Rotation2d{wpi::units::degree_t{yawDeg}}});
    nt.FlushLocal();
  }
  LimelightResults results = camera.GetLatestResults();
  PoseEstimate mt2 = camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE);
  REQUIRE(mt2.IsValid());
  CHECK(mt2.pose.X().value() == Catch::Approx(7.20).margin(1e-3));
  CHECK(mt2.pose.Y().value() == Catch::Approx(4.0).margin(1e-3));
  CHECK(mt2.pose.Rotation().Degrees().value() ==
        Catch::Approx(-5.0).margin(1e-3));
  CHECK(results.robotOrientation.interpolatedYaw.value() ==
        Catch::Approx(-5.0).margin(1e-3));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.PixelCoordsNoisyCornersAndWideFov",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(7)
      .WithPixelNoise(0.0)
      .WithPipeline(
          0, PipelineConfiguration::FromString(
                 R"({"pipeline_type":"pipe_fiducial","send_corners":1})"))
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  LimelightResults clean = camera.GetLatestResults();
  REQUIRE(clean.fiducialTargets.size() == 1u);
  CHECK(clean.fiducialTargets[0].txPixels == Catch::Approx(639.5).margin(1e-2));
  CHECK(clean.fiducialTargets[0].tyPixels == Catch::Approx(399.5).margin(1e-2));
  const auto cleanCorners = clean.fiducialTargets[0].corners;
  REQUIRE(cleanCorners.size() == 4u);

  sim.WithPixelNoise(3.0);
  StepFrame();
  sim.Update(kRobotAtCenter);
  nt.FlushLocal();
  const auto noisyCorners =
      camera.GetLatestResults().fiducialTargets[0].corners;
  REQUIRE(noisyCorners.size() == 4u);
  double maxDiff = 0.0;
  for (size_t i = 0; i < 4; ++i) {
    maxDiff =
        std::max(maxDiff, std::hypot(noisyCorners[i][0] - cleanCorners[i][0],
                                     noisyCorners[i][1] - cleanCorners[i][1]));
  }
  CHECK(maxDiff > 0.1);

  constexpr const char* kEdgeTagMap =
      "{\"fiducials\":[{\"family\":\"apriltag3_36h11_classic\",\"id\":1,"
      "\"size\":165.1,\"transform\":[-1,0,0,1,0,-1,0,5,0,0,1,0.5,0,0,0,1],"
      "\"unique\":true}],\"type\":\"frc\",\"fieldlength\":16.0,"
      "\"fieldwidth\":8.0}";
  Limelight wideCam{SimCameraName()};
  LimelightSim wideSim{wideCam, LimelightHardware{1280, 800, 160_deg, 90_Hz}};
  wideSim.WithPixelNoise(0.0)
      .WithMaxRange(10.0_m)
      .WithMaxViewAngle(89_deg)
      .WithFieldMap(FieldMap::FromString(kEdgeTagMap))
      .WithCameraPose(kCameraPose);
  wideSim.Update(kRobotAtCenter);
  nt.FlushLocal();
  CHECK(wideSim.GetVisibleTagIds() == std::vector<int>{1});

  Limelight pitchedCam{SimCameraName()};
  LimelightSim pitchedSim{pitchedCam, LimelightHardware::LIMELIGHT_4};
  pitchedSim.WithCaptureLatency(0_ms, 0_ms)
      .WithTargetingLatency(0_ms, 0_ms)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(wpi::math::Pose3d{
          0_m, 0_m, 0.5_m, wpi::math::Rotation3d{0_deg, 15_deg, 90_deg}});
  pitchedSim.Update(wpi::math::Pose3d{
      0_m, 0_m, 0_m, wpi::math::Rotation3d{0_deg, 0_deg, 30_deg}});
  nt.FlushLocal();
  const auto& imu = pitchedCam.GetLatestResults().imu;
  CHECK(imu.roll.value() == Catch::Approx(0.0).margin(1e-3));
  CHECK(imu.pitch.value() == Catch::Approx(15.0).margin(1e-3));
  CHECK(imu.yaw.value() == Catch::Approx(0.0).margin(1e-3));
  CHECK(imu.accelX ==
        Catch::Approx(-9.81 * std::sin(15.0 * std::numbers::pi / 180.0))
            .margin(1e-3));
  StepFrame();
  pitchedSim.WithCameraPose(kCameraPose);
  pitchedSim.Update(wpi::math::Pose3d{
      0_m, 0_m, 0_m, wpi::math::Rotation3d{5_deg, 0_deg, 0_deg}});
  nt.FlushLocal();
  CHECK(pitchedCam.GetLatestResults().imu.roll.value() ==
        Catch::Approx(5.0).margin(1e-3));
}

TEST_CASE_METHOD(LimelightSimFixture,
                 "LimelightSimTest.ImuModesSeedOffsetAndDriveMegaTag2",
                 "[LimelightSimTest]") {
  std::string name = SimCameraName();
  auto nt = wpi::nt::NetworkTableInstance::GetDefault();
  struct ResetGuard {
    ~ResetGuard() { Limelight::SetSharedRobotOrientation(0_deg); }
  } resetGuard;
  Limelight camera{name};
  LimelightSim sim{camera, LimelightHardware::LIMELIGHT_4};
  sim.WithSeed(1)
      .WithPixelNoise(0.0)
      .WithCaptureLatency(0_ms, 0_ms)
      .WithTargetingLatency(0_ms, 0_ms)
      .WithFieldMap(FieldMap::FromString(kFieldMap))
      .WithCameraPose(kCameraPose);

  camera.SetIMUMode(IMUMode::INTERNAL);
  nt.FlushLocal();
  sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{10_deg}});
  nt.FlushLocal();
  LimelightResults booted = camera.GetLatestResults();
  CHECK(booted.robotOrientation.imuMode == IMUMode::INTERNAL);
  CHECK(booted.imu.yaw.value() == Catch::Approx(0.0).margin(1e-3));
  CHECK(booted.imu.yawOffset.value() == Catch::Approx(0.0).margin(1e-3));
  CHECK(booted.imu.robotYaw.value() == Catch::Approx(0.0).margin(1e-3));

  camera.SetIMUMode(IMUMode::EXTERNAL_SEED_INTERNAL);
  Limelight::SetSharedRobotOrientation(10_deg);
  nt.FlushLocal();
  StepFrame();
  sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{10_deg}});
  nt.FlushLocal();
  LimelightResults seeded = camera.GetLatestResults();
  CHECK(seeded.imu.yawOffset.value() == Catch::Approx(-10.0).margin(1e-3));
  CHECK(seeded.imu.robotYaw.value() == Catch::Approx(10.0).margin(1e-3));
  CHECK(seeded.imu.yaw.value() == Catch::Approx(0.0).margin(1e-3));

  camera.SetIMUMode(IMUMode::INTERNAL);
  Limelight::SetSharedRobotOrientation(0_deg);
  nt.FlushLocal();
  StepFrame();
  sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{15_deg}});
  nt.FlushLocal();
  LimelightResults afterTurn = camera.GetLatestResults();
  PoseEstimate internalMt2 =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE);
  CHECK(afterTurn.imu.yawOffset.value() == Catch::Approx(-10.0).margin(1e-3));
  CHECK(afterTurn.imu.yaw.value() == Catch::Approx(5.0).margin(1e-3));
  CHECK(afterTurn.imu.robotYaw.value() == Catch::Approx(15.0).margin(1e-3));
  CHECK(afterTurn.robotOrientation.interpolatedYaw.value() ==
        Catch::Approx(15.0).margin(1e-3));
  REQUIRE(internalMt2.IsValid());
  CHECK(internalMt2.pose.X().value() == Catch::Approx(8.0).margin(1e-3));
  CHECK(internalMt2.pose.Y().value() == Catch::Approx(4.0).margin(1e-3));
  CHECK(internalMt2.pose.Rotation().Degrees().value() ==
        Catch::Approx(15.0).margin(1e-3));

  camera.SetIMUMode(IMUMode::EXTERNAL_SEED_INTERNAL);
  Limelight::SetSharedRobotOrientation(30_deg);
  nt.FlushLocal();
  StepFrame();
  sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{15_deg}});
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().imu.yawOffset.value() ==
        Catch::Approx(-25.0).margin(1e-3));

  camera.SetIMUMode(IMUMode::INTERNAL_MT1_ASSIST);
  camera.SetIMUAssistAlpha(0.05);
  nt.FlushLocal();
  for (int i = 0; i < 15; ++i) {
    StepFrame();
    sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{15_deg}});
    nt.FlushLocal();
  }
  CHECK(camera.GetLatestResults().imu.yawOffset.value() > -16.0);

  camera.SetIMUMode(IMUMode::INTERNAL_EXTERNAL_ASSIST);
  Limelight::SetSharedRobotOrientation(25_deg);
  nt.FlushLocal();
  for (int i = 0; i < 30; ++i) {
    StepFrame();
    sim.Update(wpi::math::Pose2d{8.0_m, 4.0_m, wpi::math::Rotation2d{15_deg}});
    nt.FlushLocal();
  }
  CHECK(camera.GetLatestResults().imu.robotYaw.value() > 23.0);
}
