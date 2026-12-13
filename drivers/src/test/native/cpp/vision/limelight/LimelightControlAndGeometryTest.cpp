// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <wpi/math/geometry/Pose2d.hpp>
#include <wpi/math/geometry/Pose3d.hpp>
#include <wpi/math/geometry/Rotation2d.hpp>
#include <wpi/math/geometry/Translation3d.hpp>
#include <wpi/nt/NetworkTable.hpp>
#include <wpi/nt/NetworkTableInstance.hpp>
#include <wpi/system/Filesystem.hpp>

#include "MsgPackFixture.hpp"
#include "wpi/drivers/vision/limelight/Limelight.hpp"

using wpi::limelight::DownscaleOverride;
using wpi::limelight::FiducialTarget;
using wpi::limelight::FieldMap;
using wpi::limelight::IMUMode;
using wpi::limelight::LEDMode;
using wpi::limelight::Limelight;
using wpi::limelight::PipelineConfiguration;
using namespace wpi::units::literals;

namespace {

constexpr double kEpsilon = 1e-9;
std::atomic<int> gCameraNumber{0};

std::vector<double> Doubles(std::initializer_list<double> values) {
  return std::vector<double>{values};
}

void ExpectDoubleArrayNear(const std::vector<double>& expected,
                           const std::vector<double>& actual) {
  REQUIRE(expected.size() == actual.size());
  for (size_t i = 0; i < expected.size(); i++) {
    CHECK(actual[i] == Catch::Approx(expected[i]).margin(kEpsilon));
  }
}

}  // namespace

TEST_CASE(
    "LimelightControlAndGeometryTest.ControlMethodsPublishTheDocumentedValues",
    "[LimelightControlAndGeometryTest]") {
  std::string name = "control-test-" + std::to_string(++gCameraNumber);
  std::shared_ptr<wpi::nt::NetworkTable> table =
      wpi::nt::NetworkTableInstance::GetDefault().GetTable(name);
  Limelight camera{name};
  camera.WithTelemetry(wpi::limelight::TelemetryMode::OFF);

  camera.SetPipelineIndex(42);
  camera.SetPriorityTagIdOverride(-5);
  camera.SetLEDMode(LEDMode::FORCE_BLINK);
  camera.SetCropWindowOverride(2, -2, 0.5, -0.5);
  camera.SetKeystoneOverride(2, -2);
  camera.SetFiducial3DOffsetOverride(0.1_m, -0.2_m, 0.3_m);
  camera.SetRobotOrientation(10_deg, 20_deg_per_s, 30_deg, 40_deg_per_s, 50_deg,
                             60_deg_per_s, false);
  camera.SetIMUMode(IMUMode::INTERNAL_EXTERNAL_ASSIST);
  camera.SetIMUAssistAlpha(2);
  camera.SetThrottle(-1);
  std::array<int, 3> filters{-1, 4, 9};
  camera.SetFiducialIdFiltersOverride(filters);
  camera.SetFiducialDownscalingOverride(DownscaleOverride::X3);
  camera.SetCameraPoseRobotSpaceOverride(1_m, 2_m, 3_m, 4_deg, 5_deg, 6_deg,
                                         false);
  std::array<double, 3> pythonData{7, 8, 9};
  camera.SetPythonScriptData(pythonData);
  camera.TriggerSnapshot();
  camera.TriggerSnapshot();
  camera.ResetCounter();
  camera.ResetCounter();
  camera.ResetCounter();
  camera.SetRewindEnabled(false);
  camera.TriggerRewindCapture(200_s);
  camera.TriggerRewindCapture(0_s);

  CHECK(table->GetEntry("pipeline").GetDouble(-1) ==
        Catch::Approx(9).margin(kEpsilon));
  CHECK(table->GetEntry("priorityid").GetDouble(0) ==
        Catch::Approx(-1).margin(kEpsilon));
  CHECK(table->GetEntry("ledMode").GetDouble(-1) ==
        Catch::Approx(2).margin(kEpsilon));
  ExpectDoubleArrayNear(Doubles({-1, 1, -0.5, 0.5}),
                        table->GetEntry("crop").GetDoubleArray({}));
  ExpectDoubleArrayNear(Doubles({0.95, -0.95}),
                        table->GetEntry("keystone_set").GetDoubleArray({}));
  ExpectDoubleArrayNear(
      Doubles({0.1, -0.2, 0.3}),
      table->GetEntry("fiducial_offset_set").GetDoubleArray({}));
  ExpectDoubleArrayNear(
      Doubles({10, 20, 30, 40, 50, 60}),
      table->GetEntry("robot_orientation_set").GetDoubleArray({}));
  CHECK(1 ==
        table->GetEntry("robot_orientation_ignoreshared_set").GetInteger(-1));
  CHECK(table->GetEntry("imumode_set").GetDouble(-1) ==
        Catch::Approx(4).margin(kEpsilon));
  CHECK(table->GetEntry("imuassistalpha_set").GetDouble(-1) ==
        Catch::Approx(1).margin(kEpsilon));
  CHECK(table->GetEntry("throttle_set").GetDouble(-1) ==
        Catch::Approx(0).margin(kEpsilon));
  ExpectDoubleArrayNear(
      Doubles({4, 9}),
      table->GetEntry("fiducial_id_filters_set").GetDoubleArray({}));
  CHECK(table->GetEntry("fiducial_downscale_set").GetDouble(-1) ==
        Catch::Approx(4).margin(kEpsilon));
  ExpectDoubleArrayNear(
      Doubles({1, 2, 3, 4, 5, 6}),
      table->GetEntry("camerapose_robotspace_set").GetDoubleArray({}));
  ExpectDoubleArrayNear(Doubles({7, 8, 9}),
                        table->GetEntry("llrobot").GetDoubleArray({}));
  CHECK(table->GetEntry("snapshot").GetDouble(-1) ==
        Catch::Approx(2).margin(kEpsilon));
  CHECK(table->GetEntry("reset_counter_set").GetDouble(-1) ==
        Catch::Approx(3).margin(kEpsilon));
  CHECK(table->GetEntry("rewind_enable_set").GetDouble(-1) ==
        Catch::Approx(0).margin(kEpsilon));
  ExpectDoubleArrayNear(Doubles({2, 1}),
                        table->GetEntry("capture_rewind").GetDoubleArray({}));

  camera.SetUseSharedOrientation(true);
  CHECK(0 ==
        table->GetEntry("robot_orientation_ignoreshared_set").GetInteger(-1));

  camera.SetFiducial3DOffsetOverride(wpi::math::Translation3d{
      wpi::units::meter_t{0.4}, wpi::units::meter_t{0.5},
      wpi::units::meter_t{0.6}});
  ExpectDoubleArrayNear(
      Doubles({0.4, 0.5, 0.6}),
      table->GetEntry("fiducial_offset_set").GetDoubleArray({}));

  camera.ClearPriorityTagIdOverride();
  camera.ClearFiducialIdFiltersOverride();
  camera.ClearFiducial3DOffsetOverride();
  camera.ClearCropWindowOverride();
  camera.ClearKeystoneOverride();
  camera.ClearFiducialDownscalingOverride();
  camera.ClearCameraPoseRobotSpaceOverride();
  CHECK(table->GetEntry("priorityid").GetDouble(0) ==
        Catch::Approx(-1).margin(kEpsilon));
  ExpectDoubleArrayNear(
      Doubles({0, 0, 0}),
      table->GetEntry("fiducial_offset_set").GetDoubleArray({}));
  ExpectDoubleArrayNear(Doubles({-1, 1, -1, 1}),
                        table->GetEntry("crop").GetDoubleArray({}));
  ExpectDoubleArrayNear(Doubles({0, 0}),
                        table->GetEntry("keystone_set").GetDoubleArray({}));
  CHECK(table->GetEntry("fiducial_downscale_set").GetDouble(-1) ==
        Catch::Approx(0).margin(kEpsilon));
  ExpectDoubleArrayNear(
      Doubles({0, 0, 0, 0, 0, 0}),
      table->GetEntry("camerapose_robotspace_set").GetDoubleArray({}));
  CHECK(table->GetEntry("fiducial_id_filters_set")
            .GetDoubleArray(Doubles({9}))
            .empty());
}

TEST_CASE(
    "LimelightControlAndGeometryTest.TargetPoseAccessorsConvertArraysToPose3d",
    "[LimelightControlAndGeometryTest]") {
  wpi::limelight::LimelightResults decoded =
      Limelight::Decode(msgpack_fixture::Encode(msgpack_fixture::MakeMap({
          {"Fiducial",
           msgpack_fixture::MakeList({msgpack_fixture::MakeMap({
               {"t6c_ts", msgpack_fixture::Doubles({1, 2, 3, 0, 0, 90})},
               {"t6r_fs_orb", msgpack_fixture::Doubles({4, 5, 6, 0, 0, 0})},
           })})},
          {"Retro",
           msgpack_fixture::MakeList({msgpack_fixture::MakeMap({
               {"t6r_fs", msgpack_fixture::Doubles({7, 8, 9, 0, 0, 0})},
           })})},
      })));
  REQUIRE(decoded.fiducialTargets.size() == 1u);
  const FiducialTarget& tag = decoded.fiducialTargets[0];
  wpi::math::Pose3d cam = tag.GetCameraPoseTargetSpace();
  CHECK(cam.X().value() == Catch::Approx(1).margin(kEpsilon));
  CHECK(cam.Y().value() == Catch::Approx(2).margin(kEpsilon));
  CHECK(cam.Z().value() == Catch::Approx(3).margin(kEpsilon));
  CHECK(cam.Rotation().Z().value() ==
        Catch::Approx(std::numbers::pi / 2).margin(kEpsilon));
  CHECK(tag.GetRobotPoseFieldSpaceMT2().X().value() ==
        Catch::Approx(4).margin(kEpsilon));
  CHECK(wpi::math::Pose3d{} == tag.GetTargetPoseRobotSpace());

  REQUIRE(decoded.retroTargets.size() == 1u);
  CHECK(decoded.retroTargets[0].GetRobotPoseFieldSpace().X().value() ==
        Catch::Approx(7).margin(kEpsilon));
}

TEST_CASE(
    "LimelightControlAndGeometryTest."
    "SharedOrientationPublishesOnceForAllCameras",
    "[LimelightControlAndGeometryTest]") {
  Limelight::SetSharedRobotOrientation(1_deg, 2_deg_per_s, 3_deg, 4_deg_per_s,
                                       5_deg, 6_deg_per_s);

  std::vector<double> orientation = wpi::nt::NetworkTableInstance::GetDefault()
                                        .GetTable("limelightshared")
                                        ->GetEntry("robot_orientation_set")
                                        .GetDoubleArray({});

  ExpectDoubleArrayNear(Doubles({1, 2, 3, 4, 5, 6}), orientation);

  Limelight::SetSharedRobotOrientation(wpi::math::Rotation2d{90_deg});
  std::vector<double> rotationOrientation =
      wpi::nt::NetworkTableInstance::GetDefault()
          .GetTable("limelightshared")
          ->GetEntry("robot_orientation_set")
          .GetDoubleArray({});
  ExpectDoubleArrayNear(Doubles({90, 0, 0, 0, 0, 0}), rotationOrientation);
  Limelight::SetSharedRobotOrientation(0_deg);
}

// In simulation the deploy directory is <working dir>/src/main/deploy, so
// tests place fixtures there and remove them afterwards.
static std::filesystem::path DeployFile(const std::string& fileName,
                                        std::string_view contents) {
  std::filesystem::path deployDir{wpi::filesystem::GetDeployDirectory()};
  std::filesystem::create_directories(deployDir);
  std::filesystem::path file = deployDir / fileName;
  std::ofstream out{file, std::ios::binary};
  out << contents;
  return file;
}

TEST_CASE(
    "LimelightControlAndGeometryTest."
    "PipelineConfigurationOverridePublishesContentsAndEnableFlag",
    "[LimelightControlAndGeometryTest]") {
  std::string name = "control-test-" + std::to_string(++gCameraNumber);
  std::shared_ptr<wpi::nt::NetworkTable> table =
      wpi::nt::NetworkTableInstance::GetDefault().GetTable(name);
  Limelight camera{name};
  camera.WithTelemetry(wpi::limelight::TelemetryMode::OFF);

  camera.SetPipelineConfigurationOverride(
      PipelineConfiguration::FromString("vpr-contents"));
  camera.SetPipelineIndex(99);

  CHECK("vpr-contents" == table->GetEntry("codepipeline_set").GetString(""));
  CHECK(1 == table->GetEntry("codepipeline_enable_set").GetInteger(-1));
  CHECK(table->GetEntry("pipeline").GetDouble(-1) ==
        Catch::Approx(9).margin(kEpsilon));

  camera.SetPipelineConfigurationOverride(
      PipelineConfiguration::FromString("vpr-staged"), false);
  CHECK("vpr-staged" == table->GetEntry("codepipeline_set").GetString(""));
  CHECK(0 == table->GetEntry("codepipeline_enable_set").GetInteger(-1));

  camera.SetUsePipelineConfigurationOverride(true);
  CHECK(1 == table->GetEntry("codepipeline_enable_set").GetInteger(-1));

  camera.SetUsePipelineConfigurationOverride(false);
  CHECK(0 == table->GetEntry("codepipeline_enable_set").GetInteger(-1));

  camera.ClearPipelineConfigurationOverride();
  CHECK("" == table->GetEntry("codepipeline_set").GetString("unset"));
}

TEST_CASE(
    "LimelightControlAndGeometryTest."
    "PipelineConfigurationWrapperFrontLoadsIoAndValidation",
    "[LimelightControlAndGeometryTest]") {
  std::string name = "control-test-" + std::to_string(++gCameraNumber);
  std::shared_ptr<wpi::nt::NetworkTable> table =
      wpi::nt::NetworkTableInstance::GetDefault().GetTable(name);
  Limelight camera{name};
  camera.WithTelemetry(wpi::limelight::TelemetryMode::OFF);

  auto fromString = PipelineConfiguration::FromString("vpr-wrapped");
  CHECK(fromString.IsValid());
  CHECK(std::string("vpr-wrapped").size() == fromString.GetSizeBytes());
  camera.SetPipelineConfigurationOverride(fromString);
  CHECK("vpr-wrapped" == table->GetEntry("codepipeline_set").GetString(""));

  std::filesystem::path file =
      DeployFile(name + "-wrapped.vpr", "vpr-wrapped-deploy");
  auto fromDeploy =
      PipelineConfiguration::FromDeployDirectory(name + "-wrapped");
  std::filesystem::remove(file);
  CHECK(fromDeploy.IsValid());
  camera.SetPipelineConfigurationOverride(fromDeploy);
  CHECK("vpr-wrapped-deploy" ==
        table->GetEntry("codepipeline_set").GetString(""));

  auto missing = PipelineConfiguration::FromDeployDirectory(name + "-missing");
  auto oversize = PipelineConfiguration::FromString(std::string(
      Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES + 1, 'x'));
  CHECK_FALSE(missing.IsValid());
  CHECK_FALSE(oversize.IsValid());
  CHECK(0u == oversize.GetSizeBytes());
  CHECK(wpi::limelight::LoadStatus::READ_FAILED == missing.GetLoadStatus());
  CHECK(wpi::limelight::LoadStatus::TOO_LARGE == oversize.GetLoadStatus());
  CHECK(wpi::limelight::LoadStatus::OK == fromString.GetLoadStatus());
  auto fromEmpty = PipelineConfiguration::FromString("");
  CHECK_FALSE(fromEmpty.IsValid());
  CHECK(wpi::limelight::LoadStatus::NO_CONTENTS == fromEmpty.GetLoadStatus());
  CHECK(wpi::limelight::LoadStatus::NO_CONTENTS ==
        PipelineConfiguration::FromDeployDirectory("").GetLoadStatus());
  camera.SetPipelineConfigurationOverride(missing);
  CHECK("vpr-wrapped-deploy" ==
        table->GetEntry("codepipeline_set").GetString(""));
}

TEST_CASE("LimelightControlAndGeometryTest.SharedMapPublishesOnceForAllCameras",
          "[LimelightControlAndGeometryTest]") {
  std::shared_ptr<wpi::nt::NetworkTable> shared =
      wpi::nt::NetworkTableInstance::GetDefault().GetTable("limelightshared");

  Limelight::SetSharedMap(FieldMap::FromString("fmap-contents"));
  CHECK("fmap-contents" == shared->GetEntry("map_set").GetString(""));

  Limelight::ClearSharedMap();
  CHECK("" == shared->GetEntry("map_set").GetString("unset"));
}

TEST_CASE(
    "LimelightControlAndGeometryTest.FieldMapWrapperFrontLoadsIoAndValidation",
    "[LimelightControlAndGeometryTest]") {
  std::shared_ptr<wpi::nt::NetworkTable> shared =
      wpi::nt::NetworkTableInstance::GetDefault().GetTable("limelightshared");

  auto fromString = FieldMap::FromString("fmap-wrapped");
  CHECK(fromString.IsValid());
  CHECK(std::string("fmap-wrapped").size() == fromString.GetSizeBytes());
  Limelight::SetSharedMap(fromString);
  CHECK("fmap-wrapped" == shared->GetEntry("map_set").GetString(""));

  std::filesystem::path file =
      DeployFile("fieldmap-wrapped.fmap", "fmap-wrapped-deploy");
  auto fromDeploy = FieldMap::FromDeployDirectory("fieldmap-wrapped");
  std::filesystem::remove(file);
  CHECK(fromDeploy.IsValid());
  Limelight::SetSharedMap(fromDeploy);
  CHECK("fmap-wrapped-deploy" == shared->GetEntry("map_set").GetString(""));

  auto missing = FieldMap::FromDeployDirectory("fieldmap-missing");
  auto oversize = FieldMap::FromString(
      std::string(Limelight::MAX_SHARED_MAP_BYTES + 1, 'x'));
  auto fromEmpty = FieldMap::FromString("");
  CHECK_FALSE(missing.IsValid());
  CHECK_FALSE(oversize.IsValid());
  CHECK_FALSE(fromEmpty.IsValid());
  CHECK(wpi::limelight::LoadStatus::NO_CONTENTS == fromEmpty.GetLoadStatus());
  CHECK(wpi::limelight::LoadStatus::NO_CONTENTS ==
        FieldMap::FromDeployDirectory("").GetLoadStatus());
  CHECK(0u == oversize.GetSizeBytes());
  Limelight::SetSharedMap(missing);
  CHECK("fmap-wrapped-deploy" == shared->GetEntry("map_set").GetString(""));
  Limelight::ClearSharedMap();
}

TEST_CASE(
    "LimelightControlAndGeometryTest.FloatingPointControlsClampInfinities",
    "[LimelightControlAndGeometryTest]") {
  std::string name = "control-test-" + std::to_string(++gCameraNumber);
  std::shared_ptr<wpi::nt::NetworkTable> table =
      wpi::nt::NetworkTableInstance::GetDefault().GetTable(name);
  Limelight camera{name};
  camera.WithTelemetry(wpi::limelight::TelemetryMode::OFF);

  constexpr double kInf = std::numeric_limits<double>::infinity();

  camera.SetIMUAssistAlpha(kInf);
  camera.SetCropWindowOverride(-kInf, kInf, -kInf, kInf);
  camera.SetKeystoneOverride(-kInf, kInf);

  CHECK(table->GetEntry("imuassistalpha_set").GetDouble(-1) ==
        Catch::Approx(1).margin(kEpsilon));
  ExpectDoubleArrayNear(Doubles({-1, 1, -1, 1}),
                        table->GetEntry("crop").GetDoubleArray({}));
  ExpectDoubleArrayNear(Doubles({-0.95, 0.95}),
                        table->GetEntry("keystone_set").GetDoubleArray({}));
}

TEST_CASE(
    "LimelightControlAndGeometryTest.GeometryConversionsUseMetersAndDegrees",
    "[LimelightControlAndGeometryTest]") {
  std::vector<double> raw = {1, 2, 3, 10, 20, 30};

  wpi::math::Pose2d pose2d = wpi::limelight::ToPose2d(raw);
  wpi::math::Pose3d pose3d = wpi::limelight::ToPose3d(raw);

  CHECK(pose2d.X().value() == Catch::Approx(1).margin(kEpsilon));
  CHECK(pose2d.Y().value() == Catch::Approx(2).margin(kEpsilon));
  CHECK(pose2d.Rotation().Degrees().value() ==
        Catch::Approx(30).margin(kEpsilon));
  CHECK(pose3d.X().value() == Catch::Approx(1).margin(kEpsilon));
  CHECK(pose3d.Y().value() == Catch::Approx(2).margin(kEpsilon));
  CHECK(pose3d.Z().value() == Catch::Approx(3).margin(kEpsilon));
  CHECK(pose3d.Rotation().X().value() ==
        Catch::Approx(10 * std::numbers::pi / 180.0).margin(kEpsilon));
  CHECK(pose3d.Rotation().Y().value() ==
        Catch::Approx(20 * std::numbers::pi / 180.0).margin(kEpsilon));
  CHECK(pose3d.Rotation().Z().value() ==
        Catch::Approx(30 * std::numbers::pi / 180.0).margin(kEpsilon));
}

TEST_CASE(
    "LimelightControlAndGeometryTest.InvalidGeometryArraysReturnOriginPoses",
    "[LimelightControlAndGeometryTest]") {
  std::vector<double> tooShort = {1, 2};
  wpi::math::Pose2d pose2d = wpi::limelight::ToPose2d(tooShort);
  wpi::math::Pose3d pose3d = wpi::limelight::ToPose3d({});

  CHECK(pose2d.X().value() == Catch::Approx(0).margin(kEpsilon));
  CHECK(pose2d.Y().value() == Catch::Approx(0).margin(kEpsilon));
  CHECK(pose3d.X().value() == Catch::Approx(0).margin(kEpsilon));
  CHECK(pose3d.Y().value() == Catch::Approx(0).margin(kEpsilon));
  CHECK(pose3d.Z().value() == Catch::Approx(0).margin(kEpsilon));
}

TEST_CASE(
    "LimelightControlAndGeometryTest."
    "FiducialDistanceHelpersUseThreeDimensionalTranslation",
    "[LimelightControlAndGeometryTest]") {
  wpi::limelight::LimelightResults decoded =
      Limelight::Decode(msgpack_fixture::Encode(msgpack_fixture::MakeMap({
          {"Fiducial",
           msgpack_fixture::MakeList({msgpack_fixture::MakeMap({
               {"t6t_cs", msgpack_fixture::Doubles({3, 4, 12, 0, 0, 0})},
               {"t6t_rs", msgpack_fixture::Doubles({6, 8, 0, 0, 0, 0})},
           })})},
      })));
  REQUIRE(decoded.fiducialTargets.size() == 1u);
  const FiducialTarget& target = decoded.fiducialTargets[0];

  CHECK(target.GetDistanceToCamera().value() ==
        Catch::Approx(13).margin(kEpsilon));
  CHECK(target.GetDistanceToRobot().value() ==
        Catch::Approx(10).margin(kEpsilon));
}
