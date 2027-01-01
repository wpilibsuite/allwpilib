// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "MsgPackFixture.hpp"
#include "wpi/drivers/vision/limelight/Limelight.hpp"

using namespace wpi::units::literals;

using msgpack_fixture::Binary;
using msgpack_fixture::Doubles;
using msgpack_fixture::Encode;
using msgpack_fixture::MakeList;
using msgpack_fixture::MakeMap;
using msgpack_fixture::Map;
using wpi::limelight::Limelight;
using wpi::limelight::LimelightResults;

namespace {

constexpr double kEpsilon = 1e-9;

Map RetroTarget() {
  return MakeMap(
      {{"tx", 1.0},
       {"ty", 2.0},
       {"tx_nocross", 1.1},
       {"ty_nocross", 2.1},
       {"txp", 100.0},
       {"typ", 200.0},
       {"ta", 0.4},
       {"pts", MakeList({MakeList({10.0, 20.0}), MakeList({30.0, 40.0})})},
       {"t6c_ts", Doubles({1, 2, 3, 4, 5, 6})}});
}

Map Fiducial(int id, bool fielded, double ambiguity) {
  return MakeMap(
      {{"fID", static_cast<int64_t>(id)},
       {"fam", "36h11"},
       {"fielded", fielded},
       {"ambig", ambiguity},
       {"cnoise", 0.08},
       {"cnoise_n", static_cast<int64_t>(45)},
       {"tiltsig", 1.5},
       {"tx", -2.0},
       {"pts", MakeList({MakeList({320.0, 240.0}), MakeList({340.0, 240.0})})},
       {"skew", Doubles({-1, 1})},
       {"t6t_cs", Doubles({3, 4, 0, 0, 0, 0})},
       {"t6t_rs", Doubles({6, 8, 0, 0, 0, 0})},
       {"t6r_fs", Doubles({1, 2, 0, 0, 0, 30})},
       {"t6r_fs_orb", Doubles({1.1, 2.1, 0, 0, 0, 31})}});
}

Map DetectorTarget() {
  return MakeMap({{"classID", static_cast<int64_t>(3)},
                  {"class", "robot"},
                  {"conf", 0.92},
                  {"tID", static_cast<int64_t>(17)},
                  {"tx", 4.0},
                  {"ty", -1.0},
                  {"pts", MakeList({MakeList({100.0, 100.0}),
                                    MakeList({200.0, 200.0})})}});
}

Map BarcodeTarget() {
  return MakeMap(
      {{"fam", "QRCODE"},
       {"data", "LL2"},
       {"tx", 0.5},
       {"pts", MakeList({MakeList({1.0, 2.0}), MakeList({3.0, 4.0})})}});
}

Map OCRTarget() {
  return MakeMap({{"valid", true},
                  {"regionId", static_cast<int64_t>(2)},
                  {"text", "123.4 psi"},
                  {"confidence", 0.98},
                  {"numericValue", 123.4},
                  {"hasNumericValue", true},
                  {"digitCount", static_cast<int64_t>(4)},
                  {"unit", "psi"},
                  {"isCounter", false},
                  {"ratePerMin", 0.0},
                  {"alarmState", static_cast<int64_t>(1)},
                  {"alarmString", "high"},
                  {"bbox", Doubles({10, 20, 30, 40})},
                  {"processingTimeMs", 2.2}});
}

Map Hardware() {
  return MakeMap({{"temp", 54.5},
                  {"cpu", 24.0},
                  {"ram", 31.0},
                  {"fps", 89.5},
                  {"dfree", static_cast<int64_t>(1024)},
                  {"dtot", static_cast<int64_t>(4096)},
                  {"cid", "imx"},
                  {"hailo", MakeMap({{"present", true},
                                     {"type", "HAILO8"},
                                     {"temp", 61.0},
                                     {"power", 3.5},
                                     {"throttle", false}})}});
}

Map Rewind() {
  return MakeMap({{"enabled", true},
                  {"storedSeconds", 4.5},
                  {"frameCount", static_cast<int64_t>(120)},
                  {"bufferUsage", 0.6},
                  {"flushing", false},
                  {"latpen", static_cast<int64_t>(350)}});
}

Map Intrinsics() {
  return MakeMap(
      {{"customcal", true},
       {"hfov", 82.0},
       {"vfov", 52.0},
       {"resw", 1280.0},
       {"resh", 800.0},
       {"cameramatrix", Doubles({700, 0, 640, 0, 700, 400, 0, 0, 1})},
       {"distcoeffs", Doubles({0.1, -0.2, 0, 0, 0})}});
}

}  // namespace

TEST_CASE("Decodes a complete results envelope") {
  Map envelope = MakeMap({
      {"v", true},
      {"ts", 123.5},
      {"ts_us", static_cast<int64_t>(123'500'000)},
      {"ts_sys", static_cast<int64_t>(1'700'000'000'000'000)},
      {"ts_nt", static_cast<int64_t>(5'000'000)},
      {"fidx", static_cast<int64_t>(42)},
      {"tl", 11.5},
      {"cl", 6.25},
      {"pID", static_cast<int64_t>(3)},
      {"pTYPE", "pipe_fiducial"},
      {"focus_metric", 88.0},
      {"stdev_mt1", Doubles({1, 2, 3, 4, 5, 6})},
      {"stdev_mt2", Doubles({6, 5, 4, 3, 2, 1})},
      {"botpose_wpiblue", Doubles({1, 2, 0.3, 4, 5, 30})},
      {"botpose_wpired", Doubles({16, 6, 0.3, 4, 5, -150})},
      {"botpose_orb_wpiblue", Doubles({1.1, 2.1, 0.4, 0, 0, 31})},
      {"botpose_orb_wpired", Doubles({15.9, 5.9, 0.4, 0, 0, -149})},
      {"botpose_tagcount", static_cast<int64_t>(2)},
      {"botpose_span", 3.5},
      {"botpose_avgdist", 2.75},
      {"botpose_avgarea", 0.8},
      {"t6c_rs", Doubles({0.25, -0.1, 0.5, 0, 15, 180})},
      {"PythonOut", Doubles({7, 8, 9})},
      {"tx", -4.25},
      {"ty", 2.5},
      {"txnc", -4.0},
      {"tync", 2.25},
      {"ta", 1.75},
      {"tdist", 3.2},
      {"Retro", MakeList({RetroTarget()})},
      {"Fiducial",
       MakeList({Fiducial(7, true, 0.12), Fiducial(8, false, 0.22)})},
      {"Detector", MakeList({DetectorTarget()})},
      {"Classifier", MakeList({MakeMap({{"classID", static_cast<int64_t>(4)},
                                        {"class", "cone"},
                                        {"conf", 0.81}})})},
      {"ClassifierRejected",
       MakeList({MakeMap({{"classID", static_cast<int64_t>(5)},
                          {"class", "cube"},
                          {"conf", 0.35}})})},
      {"Barcode", MakeList({BarcodeTarget()})},
      {"Counter", MakeList({MakeMap({{"classID", static_cast<int64_t>(2)},
                                     {"class", "part"},
                                     {"count", static_cast<int64_t>(14)}})})},
      {"OCR", MakeList({OCRTarget()})},
      {"imu", MakeMap({{"quat", Doubles({0.5, 0.5, 0.5, 0.5})},
                       {"yaw_offset", 9.0},
                       {"data", Doubles({40, 1, 2, 3, 4, 5, 6, 7, 8, 9})}})},
      {"hw", Hardware()},
      {"rewind", Rewind()},
      {"botorient", MakeMap({{"imumode", static_cast<int64_t>(4)},
                             {"alpha", 0.004},
                             {"interpbotyaw", 39.5}})},
      {"intrinsics", Intrinsics()},
      {"imgsrc", static_cast<int64_t>(2)},
      {"hwtype", static_cast<int64_t>(6)},
      {"uirefresh", static_cast<int64_t>(99)},
      {"ignorent", false},
      {"ntconnected", true},
      {"future_data",
       MakeMap({{"nested", MakeList({static_cast<int64_t>(1),
                                     MakeMap({{"deeper", "ignored"}})})}})},
  });

  LimelightResults results = Limelight::Decode(Encode(envelope));

  CHECK(results.error.empty());
  CHECK(results.valid);
  CHECK(results.frameIndex == 42);
  CHECK(results.pipelineIndex == 3);
  CHECK(results.pipelineType == "pipe_fiducial");
  CHECK(results.tx.value() == Catch::Approx(-4.25).margin(kEpsilon));
  CHECK(results.ty.value() == Catch::Approx(2.5).margin(kEpsilon));
  CHECK(results.GetTargetCount() == 6);
  CHECK(results.GetPrimaryTagId() == 7);
  CHECK(wpi::limelight::LimelightResults{}.GetPrimaryTagId() == -1);
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT2_WPIBLUE) ==
        wpi::math::Pose3d{wpi::math::Translation3d{1.1_m, 2.1_m, 0.4_m},
                          wpi::math::Rotation3d{0_deg, 0_deg, 31_deg}});
  CHECK(results.pythonOutput == Doubles({7, 8, 9}));

  REQUIRE(results.fiducialTargets.size() == 2u);
  CHECK(results.fiducialTargets[0].fiducialId == 7);
  CHECK(results.fiducialTargets[0].fielded);
  CHECK_FALSE(results.fiducialTargets[1].fielded);
  CHECK(results.fiducialTargets[0].ambiguity ==
        Catch::Approx(0.12).margin(kEpsilon));
  CHECK(results.fiducialTargets[0].cornerNoisePixels ==
        Catch::Approx(0.08).margin(kEpsilon));
  CHECK(results.fiducialTargets[0].cornerNoiseFrameCount == 45);
  CHECK(results.fiducialTargets[0].tiltSigma.value() ==
        Catch::Approx(1.5).margin(kEpsilon));
  CHECK(wpi::limelight::FiducialTarget{}.cornerNoisePixels == -1);
  CHECK(wpi::limelight::FiducialTarget{}.tiltSigma.value() == -1);
  CHECK(results.hardware.fps == Catch::Approx(89.5).margin(kEpsilon));
  REQUIRE_FALSE(results.fiducialTargets[0].corners.empty());
  CHECK(results.fiducialTargets[0].corners[0] == Doubles({320, 240}));
  CHECK(results.fiducialTargets[0].GetDistanceToCamera().value() ==
        Catch::Approx(5.0).margin(kEpsilon));

  REQUIRE(results.detectorTargets.size() == 1u);
  CHECK(results.detectorTargets[0].className == "robot");
  CHECK(results.detectorTargets[0].trackId == 17);
  REQUIRE(results.classifierTargets.size() == 1u);
  CHECK(results.classifierTargets[0].className == "cone");
  REQUIRE(results.classifierTargetsRejected.size() == 1u);
  CHECK(results.classifierTargetsRejected[0].className == "cube");
  REQUIRE(results.barcodeTargets.size() == 1u);
  CHECK(results.barcodeTargets[0].family == "QRCODE");
  CHECK(results.barcodeTargets[0].data == "LL2");
  REQUIRE(results.counterTargets.size() == 1u);
  CHECK(results.counterTargets[0].count == 14);
  REQUIRE(results.ocrTargets.size() == 1u);
  CHECK(results.ocrTargets[0].text == "123.4 psi");

  CHECK(results.imu.quaternion == wpi::math::Quaternion{0.5, 0.5, 0.5, 0.5});
  CHECK(results.imu.robotYaw.value() == Catch::Approx(40).margin(kEpsilon));
  CHECK(results.imu.yawOffset.value() == Catch::Approx(9).margin(kEpsilon));
  CHECK(results.imu.roll.value() == Catch::Approx(1).margin(kEpsilon));
  CHECK(results.imu.gyroZ.value() == Catch::Approx(6).margin(kEpsilon));
  CHECK(results.imu.accelZ.value() == Catch::Approx(9).margin(kEpsilon));
  CHECK(results.hardware.cpuTemp.value() ==
        Catch::Approx(54.5).margin(kEpsilon));
  CHECK(results.hardware.accelPresent);
  CHECK(results.hardware.accelType == "HAILO8");
  CHECK(results.rewind.enabled);
  CHECK(results.rewind.frameCount == 120);
  CHECK(results.rewind.stored.value() == Catch::Approx(4.5).margin(kEpsilon));
  CHECK(results.robotOrientation.imuMode ==
        wpi::limelight::IMUMode::INTERNAL_EXTERNAL_ASSIST);
  CHECK(results.intrinsics.customCalibration);
  CHECK(results.intrinsics.cameraMatrix ==
        Doubles({700, 0, 640, 0, 700, 400, 0, 0, 1}));
}

TEST_CASE("Decodes override and shared map state") {
  LimelightResults results = Limelight::Decode(
      Encode(MakeMap({{"codepipeline", static_cast<int64_t>(1)},
                      {"codepipelinestate", std::string{"active"}},
                      {"codemap", static_cast<int64_t>(1)},
                      {"codemapstate", std::string{"parseError"}}})));

  CHECK(results.pipelineConfigurationOverrideActive);
  CHECK(results.pipelineConfigurationOverrideState ==
        wpi::limelight::PipelineConfigurationOverrideState::ACTIVE);
  CHECK(results.sharedMapActive);
  CHECK(results.sharedMapState == wpi::limelight::SharedMapState::PARSE_ERROR);

  LimelightResults defaults =
      Limelight::Decode(Encode(MakeMap({{"v", static_cast<int64_t>(1)}})));
  CHECK_FALSE(defaults.pipelineConfigurationOverrideActive);
  CHECK(defaults.pipelineConfigurationOverrideState ==
        wpi::limelight::PipelineConfigurationOverrideState::OFF);
  CHECK_FALSE(defaults.sharedMapActive);
  CHECK(defaults.sharedMapState == wpi::limelight::SharedMapState::OFF);
}

TEST_CASE("Timestamped decode uses the network tables timebase") {
  LimelightResults results = Limelight::Decode(
      Encode(MakeMap({{"fidx", static_cast<int64_t>(9)}})), 12'345'678'000);

  CHECK(results.frameIndex == 9);
  CHECK(results.receiveTimestamp.value() ==
        Catch::Approx(12'345'678'000 / wpi::limelight::NT_TICKS_PER_SECOND)
            .margin(kEpsilon));
  CHECK(results.error.empty());
}

TEST_CASE("Skips unknown nested values without losing following fields") {
  std::vector<uint8_t> envelope = Encode(MakeMap({
      {"unknown",
       MakeList({MakeMap({{"a", MakeList({static_cast<int64_t>(1),
                                          static_cast<int64_t>(2),
                                          static_cast<int64_t>(3)})}}),
                 MakeMap({{"b", Binary{1, 2, 3}}})})},
      {"tx", 6.75},
      {"pTYPE", "after_unknown"},
  }));

  LimelightResults results = Limelight::Decode(envelope);

  CHECK(results.error.empty());
  CHECK(results.tx.value() == Catch::Approx(6.75).margin(kEpsilon));
  CHECK(results.pipelineType == "after_unknown");
}

TEST_CASE("Known key with unexpected type is skipped not fatal") {
  std::vector<uint8_t> envelope = Encode(MakeMap({
      {"tx", "not-a-number"},
      {"botpose", static_cast<int64_t>(7)},
      {"pTYPE", static_cast<int64_t>(12)},
      {"imu", "not-a-map"},
      {"ty", 2.5},
  }));

  LimelightResults results = Limelight::Decode(envelope);

  CHECK(results.error.empty());
  CHECK(results.tx.value() == Catch::Approx(0.0).margin(kEpsilon));
  CHECK(results.robotPoseMT1 == wpi::math::Pose3d{});
  CHECK(results.pipelineType == "");
  CHECK(results.ty.value() == Catch::Approx(2.5).margin(kEpsilon));
}

TEST_CASE("Short pose arrays read as no pose and long ones truncate to six") {
  std::vector<uint8_t> envelope = Encode(MakeMap({
      {"botpose_wpiblue", Doubles({1, 2, 3})},
      {"botpose_orb_wpiblue", Doubles({1, 2, 3, 4, 5, 6, 7})},
      {"stdev_mt1", Doubles({})},
  }));

  LimelightResults results = Limelight::Decode(envelope);

  CHECK(results.error.empty());
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT1_WPIBLUE) ==
        wpi::math::Pose3d{});
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT2_WPIBLUE) ==
        wpi::math::Pose3d{wpi::math::Translation3d{1_m, 2_m, 3_m},
                          wpi::math::Rotation3d{4_deg, 5_deg, 6_deg}});
  CHECK(results.stdDevsMT1 == std::array<double, 6>{});
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT2_WPIRED) ==
        wpi::math::Pose3d{});
}

TEST_CASE("Non-numeric pose elements read as no pose") {
  std::vector<uint8_t> envelope = Encode(MakeMap({
      {"botpose_wpiblue", MakeList({nullptr, 2.0, 0.0, 0.0, 0.0, 15.0})},
      {"botpose_orb_wpiblue", MakeList({4.2, "bad", 0.0, 0.0, 0.0, 90.0})},
      {"botpose_orb_wpired",
       MakeList({MakeList({1.0}), 2.0, 0.0, 0.0, 0.0, 15.0})},
      {"tx", 3.5},
  }));

  LimelightResults results = Limelight::Decode(envelope);

  CHECK(results.error.empty());
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT1_WPIBLUE) ==
        wpi::math::Pose3d{});
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT2_WPIBLUE) ==
        wpi::math::Pose3d{});
  CHECK(results.GetRobotPose(wpi::limelight::PoseEstimateType::MT2_WPIRED) ==
        wpi::math::Pose3d{});
  CHECK(results.tx.value() == Catch::Approx(3.5).margin(kEpsilon));
}

TEST_CASE("Non map target elements are skipped") {
  std::vector<uint8_t> envelope = Encode(MakeMap({
      {"Fiducial",
       MakeList({static_cast<int64_t>(1), Fiducial(3, true, 0.1), "x"})},
      {"tx", 1.0},
  }));

  LimelightResults results = Limelight::Decode(envelope);

  CHECK(results.error.empty());
  REQUIRE(results.fiducialTargets.size() == 1u);
  CHECK(results.fiducialTargets[0].fiducialId == 3);
  CHECK(results.tx.value() == Catch::Approx(1.0).margin(kEpsilon));
}

TEST_CASE("Envelope root must be a map") {
  LimelightResults results = Limelight::Decode(
      Encode(MakeList({static_cast<int64_t>(1), static_cast<int64_t>(2)})));

  CHECK_FALSE(results.error.empty());
}

TEST_CASE("Malformed envelope is reported instead of thrown") {
  std::vector<uint8_t> truncatedMap = {0x81, 0xA1, 'v'};

  LimelightResults results;
  CHECK_NOTHROW(results = Limelight::Decode(truncatedMap));

  CHECK_FALSE(results.error.empty());
  CHECK(results.error.starts_with("llmsgpack decode error:"));
}

TEST_CASE(
    "Mid-frame decode error clears partial fields and default age is inf") {
  std::vector<uint8_t> partialMap = {0x82, 0xA1, 'v', 0xC3, 0xA2, 't', 'x'};
  LimelightResults failed = Limelight::Decode(partialMap);
  CHECK_FALSE(failed.error.empty());
  CHECK_FALSE(failed.valid);

  CHECK(std::isinf(LimelightResults{}.GetAge().value()));

  LimelightResults shortQuat = Limelight::Decode(
      Encode(MakeMap({{"imu", MakeMap({{"quat", Doubles({0.5, 0.5})}})}})));
  CHECK(shortQuat.imu.quaternion == wpi::math::Quaternion{1, 0, 0, 0});
}
