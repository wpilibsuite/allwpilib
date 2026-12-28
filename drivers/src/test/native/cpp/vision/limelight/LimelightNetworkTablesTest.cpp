// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <wpi/backend/NetworkTablesTelemetryBackend.hpp>
#include <wpi/math/geometry/Pose2d.hpp>
#include <wpi/math/geometry/Pose3d.hpp>
#include <wpi/nt/NetworkTable.hpp>
#include <wpi/nt/NetworkTableInstance.hpp>
#include <wpi/nt/RawTopic.hpp>
#include <wpi/nt/StructArrayTopic.hpp>
#include <wpi/nt/ntcore_cpp.hpp>
#include <wpi/simulation/SimHooks.hpp>
#include <wpi/telemetry/Telemetry.hpp>
#include <wpi/telemetry/TelemetryRegistry.hpp>

#include "MsgPackFixture.hpp"
#include "wpi/drivers/vision/limelight/Limelight.hpp"

using wpi::limelight::Limelight;
using wpi::limelight::LimelightResults;
using wpi::limelight::PoseEstimate;
using wpi::limelight::PoseEstimateConfig;
using wpi::limelight::PoseEstimateType;
using wpi::limelight::Status;
using namespace wpi::units::literals;
using msgpack_fixture::Encode;
using msgpack_fixture::MakeList;
using msgpack_fixture::MakeMap;

namespace {

struct LimelightTest {
  bool wasPaused = wpi::sim::IsTimingPaused();

  LimelightTest() { wpi::sim::PauseTiming(); }
  ~LimelightTest() {
    if (!wasPaused) {
      wpi::sim::ResumeTiming();
    }
  }
};

std::atomic<int> gCameraNumber{0};

std::string CameraName() {
  return "nt-test-" + std::to_string(++gCameraNumber);
}

struct ScopedTelemetryBackend {
  explicit ScopedTelemetryBackend(wpi::nt::NetworkTableInstance nt) {
    wpi::telemetry::TelemetryRegistry::Reset();
    wpi::telemetry::TelemetryRegistry::RegisterBackend(
        "", std::make_shared<wpi::backend::NetworkTablesTelemetryBackend>(
                nt, "/Telemetry"));
  }
  ~ScopedTelemetryBackend() { wpi::telemetry::TelemetryRegistry::Reset(); }
};

wpi::nt::RawPublisher Publisher(wpi::nt::NetworkTableInstance nt,
                                const std::string& name) {
  return nt.GetTable(name)->GetRawTopic("results_msgpack").Publish("msgpack");
}

std::vector<uint8_t> Frame(int64_t frameIndex, bool fielded, double ambiguity,
                           double targetingLatencyMs = 10.0,
                           double captureLatencyMs = 5.0) {
  msgpack_fixture::Map fiducial = MakeMap({{"fID", static_cast<int64_t>(7)},
                                           {"fielded", fielded},
                                           {"ambig", ambiguity}});
  return Encode(MakeMap({
      {"v", true},
      {"fidx", frameIndex},
      {"tl", targetingLatencyMs},
      {"cl", captureLatencyMs},
      {"botpose_wpiblue", std::vector<double>{1, 2, 0, 0, 0, 15}},
      {"botpose_orb_wpiblue", std::vector<double>{1, 2, 0, 0, 0, 15}},
      {"botpose_tagcount", static_cast<int64_t>(1)},
      {"botpose_avgdist", 2.0},
      {"botpose_avgarea", 1.0},
      {"Fiducial", MakeList({fiducial})},
  }));
}

}  // namespace

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.StatusTracksFreshFramesAndDecodeErrors",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  CHECK(Status::NO_DATA == camera.GetStatus());
  CHECK(Status::NO_DATA == camera.GetLatestResults().status);
  CHECK_FALSE(camera.GetLatestResults().HasTarget());

  publisher.Set(Frame(1, true, 0.1), wpi::nt::Now());
  nt.FlushLocal();
  LimelightResults fresh = camera.GetLatestResults();
  CHECK(Status::OK == camera.GetStatus());
  CHECK(Status::OK == fresh.status);
  CHECK(fresh.HasTarget());
  CHECK(camera.IsConnected());
  CHECK(1 == fresh.frameIndex);

  std::vector<uint8_t> malformed = {0x81};
  wpi::sim::StepTiming(1_ms);
  publisher.Set(malformed, wpi::nt::Now());
  nt.FlushLocal();
  LimelightResults bad = camera.GetLatestResults();
  CHECK(Status::DECODE_ERROR == camera.GetStatus());
  CHECK(Status::DECODE_ERROR == bad.status);
  CHECK_FALSE(bad.HasTarget());
  CHECK(camera.IsConnected());
}

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.EmptyPayloadClearsTargetAndCountsError",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> counts =
      nt.GetTable("/Telemetry/limelight/" + name + "/counts");
  Limelight camera{name};
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  int64_t now = wpi::nt::Now();
  publisher.Set(Frame(1, true, 0.1), now - 2'000);
  nt.FlushLocal();
  CHECK(camera.GetLatestResults().HasTarget());

  publisher.Set(std::span<const uint8_t>{}, now - 1'000);
  nt.FlushLocal();
  LimelightResults empty = camera.GetLatestResults();
  std::vector<PoseEstimate> estimates =
      camera.ReadPoseEstimateQueue(PoseEstimateType::MT2_WPIBLUE);
  camera.LogTelemetry();
  nt.FlushLocal();

  CHECK(Status::DECODE_ERROR == empty.status);
  CHECK_FALSE(empty.HasTarget());
  REQUIRE(2u == estimates.size());
  CHECK(estimates[0].IsValid());
  CHECK_FALSE(estimates[1].IsValid());
  CHECK((estimates[1].rejectionFlags &
         PoseEstimateConfig::REJECT_DECODE_ERROR) != 0);
  CHECK(1 == counts->GetEntry("DECODE_ERROR").GetInteger(-1));
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest.StaleFrameMarksTheCameraUnhealthy",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  camera.WithStaleFrameThreshold(0.01_s);
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  wpi::sim::StepTiming(25_ms);
  int64_t staleTimestamp = wpi::nt::Now();
  std::vector<uint8_t> staleFrame = Frame(2, true, 0.1);
  publisher.Set(staleFrame, staleTimestamp);
  nt.FlushLocal();
  wpi::sim::StepTiming(25_ms);
  PoseEstimate staleEstimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE);
  std::vector<PoseEstimate> accepted =
      camera.ReadAcceptedPoseEstimates(PoseEstimateType::MT2_WPIBLUE);
  LimelightResults staleResults = camera.GetLatestResults();
  LimelightResults offlineResults =
      Limelight::Decode(staleFrame, staleTimestamp);
  PoseEstimate offlineEstimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, offlineResults);
  CHECK(Status::STALE == camera.GetStatus());
  CHECK(Status::STALE == staleResults.status);
  CHECK_FALSE(staleResults.HasTarget());
  CHECK(Status::OK == offlineResults.status);
  CHECK(offlineResults.HasTarget());
  CHECK_FALSE(camera.IsConnected());
  CHECK_FALSE(staleEstimate.IsValid());
  CHECK((staleEstimate.rejectionFlags & PoseEstimateConfig::REJECT_STALE) != 0);
  CHECK(PoseEstimateConfig::DescribeRejection(staleEstimate.rejectionFlags)
            .find("STALE") != std::string::npos);
  CHECK(accepted.empty());
  CHECK(offlineEstimate.IsValid());
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest.StaleThresholdClampsInfinity",
                 "[LimelightNetworkTablesTest]") {
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  std::string infiniteName = CameraName();
  Limelight camera{infiniteName};
  camera.WithStaleFrameThreshold(
      wpi::units::second_t{std::numeric_limits<double>::infinity()});
  wpi::nt::RawPublisher publisher = Publisher(nt, infiniteName);
  publisher.Set(Frame(3, true, 0.1),
                wpi::nt::Now() -
                    static_cast<int64_t>(wpi::limelight::NT_TICKS_PER_SECOND));
  nt.FlushLocal();
  CHECK(Status::OK == camera.GetStatus());
}

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.QueueReturnsEveryFrameAndCachesTheNewest",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  int64_t now = wpi::nt::Now();
  publisher.Set(Frame(10, true, 0.1), now - 3'000);
  publisher.Set(Frame(11, true, 0.1), now - 2'000);
  publisher.Set(Frame(12, true, 0.1), now - 1'000);
  nt.FlushLocal();

  std::vector<LimelightResults> frames = camera.ReadResultsQueue();

  REQUIRE(3u == frames.size());
  CHECK(10 == frames[0].frameIndex);
  CHECK(11 == frames[1].frameIndex);
  CHECK(12 == frames[2].frameIndex);
  CHECK(12 == camera.GetLatestResults().frameIndex);
  CHECK(0u == camera.ReadResultsQueue().size());
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest.AcceptedQueueDropsRejectedFrames",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  int64_t now = wpi::nt::Now();
  publisher.Set(Frame(20, true, 0.1), now - 2'000);
  publisher.Set(Frame(21, false, 0.1), now - 1'000);
  nt.FlushLocal();

  std::vector<PoseEstimate> accepted =
      camera.ReadAcceptedPoseEstimates(PoseEstimateType::MT2_WPIBLUE);

  REQUIRE(1u == accepted.size());
  CHECK(20 == accepted[0].frameIndex);
  CHECK(accepted[0].IsValid());
}

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.AcceptedQueueSortsByCaptureTimestamp",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  Limelight camera{name};
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  int64_t now = wpi::nt::Now();
  publisher.Set(Frame(22, true, 0.1, 5.0, 5.0), now - 20'000'000);
  publisher.Set(Frame(23, true, 0.1, 45.0, 5.0), now);
  nt.FlushLocal();

  std::vector<PoseEstimate> accepted =
      camera.ReadAcceptedPoseEstimates(PoseEstimateType::MT2_WPIBLUE);

  REQUIRE(2u == accepted.size());
  CHECK(23 == accepted[0].frameIndex);
  CHECK(22 == accepted[1].frameIndex);
  CHECK(accepted[0].timestamp < accepted[1].timestamp);
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest."
                 "CountersAggregateAcrossPoseTypesAndRejectionReasons",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  Limelight camera{name};
  wpi::nt::RawPublisher publisher = Publisher(nt, name);

  int64_t now = wpi::nt::Now();
  publisher.Set(Frame(30, true, 0.1), now - 3'000);
  publisher.Set(Frame(31, true, 0.9), now - 2'000);
  publisher.Set(Frame(32, false, 0.1), now - 1'000);
  nt.FlushLocal();

  std::vector<PoseEstimate> mt1 =
      camera.ReadPoseEstimateQueue(PoseEstimateType::MT1_WPIBLUE);
  camera.LogTelemetry();
  nt.FlushLocal();
  std::shared_ptr<wpi::nt::NetworkTable> counts =
      nt.GetTable("/Telemetry/limelight/" + name + "/counts");

  CHECK(3u == mt1.size());
  CHECK(3 == counts->GetEntry("processed").GetInteger(-1));
  CHECK(1 == counts->GetEntry("accepted").GetInteger(-1));
  CHECK(2 == counts->GetEntry("rejected").GetInteger(-1));
  CHECK(1 == counts->GetEntry("AMBIGUITY").GetInteger(-1));
  CHECK(1 == counts->GetEntry("TAG_COUNT").GetInteger(-1));
  CHECK(1 == counts->GetEntry("NO_FIELDED_TAGS").GetInteger(-1));

  publisher.Set(Frame(33, true, 0.1), wpi::nt::Now());
  nt.FlushLocal();
  camera.ReadPoseEstimateQueue(PoseEstimateType::MT2_WPIBLUE);
  camera.LogTelemetry();
  nt.FlushLocal();

  CHECK(4 == counts->GetEntry("processed").GetInteger(-1));
  CHECK(2 == counts->GetEntry("accepted").GetInteger(-1));
  CHECK(2 == counts->GetEntry("rejected").GetInteger(-1));
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest."
                 "NeverConnectedCameraKeepsPoseRejectionReasonsBlank",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> telemetry =
      nt.GetTable("/Telemetry/limelight/" + name);
  std::shared_ptr<wpi::nt::NetworkTable> poseTelemetry =
      telemetry->GetSubTable("MT2_WPIBLUE");

  Limelight camera{name};
  for (int i = 0; i < 3; i++) {
    PoseEstimate estimate =
        camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE);
    camera.LogTelemetry();
    nt.FlushLocal();

    CHECK(-1 == estimate.frameIndex);
    CHECK("NO_DATA" == telemetry->GetEntry("status").GetString(""));
    CHECK("" == poseTelemetry->GetEntry("rejectionReasons").GetString(""));
  }
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest."
                 "ExplicitReplayPosePublishesWithoutLiveCameraData",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> fieldTable =
      nt.GetTable("/Telemetry/limelight/" + name + "/Field");
  wpi::nt::StructArraySubscriber<wpi::math::Pose2d> fieldSub =
      fieldTable->GetStructArrayTopic<wpi::math::Pose2d>(name + "-MT2_WPIBLUE")
          .Subscribe({});
  Limelight camera{name};

  LimelightResults results =
      Limelight::Decode(Frame(40, true, 0.1), 100'000'000);

  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);
  camera.LogTelemetry();
  nt.FlushLocal();

  std::vector<wpi::math::Pose2d> fieldPoses = fieldSub.Get();
  CHECK(Status::NO_DATA == camera.GetStatus());
  CHECK(estimate.IsValid());
  CHECK("Field2d" == fieldTable->GetEntry(".type").GetString(""));
  REQUIRE(1u == fieldPoses.size());
  CHECK(fieldPoses[0].X().value() == Catch::Approx(1).margin(1e-9));
  CHECK(fieldPoses[0].Y().value() == Catch::Approx(2).margin(1e-9));
  CHECK(fieldPoses[0].Rotation().Degrees().value() ==
        Catch::Approx(15).margin(1e-9));
}

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.TelemetryPublishesCameraPoseInFieldSpace",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> poseTable =
      nt.GetTable("/Telemetry/limelight/" + name + "/MT2_WPIBLUE");
  wpi::nt::StructArraySubscriber<wpi::math::Pose3d> cameraPoseSub =
      poseTable->GetStructArrayTopic<wpi::math::Pose3d>("cameraPose_fieldspace")
          .Subscribe({});
  Limelight camera{name};

  std::vector<uint8_t> encoded = Encode(MakeMap({
      {"v", true},
      {"fidx", static_cast<int64_t>(50)},
      {"tl", 10.0},
      {"cl", 5.0},
      {"botpose_orb_wpiblue", std::vector<double>{1, 2, 0, 0, 0, 90}},
      {"t6c_rs", std::vector<double>{0.3, 0.0, 0.5, 0, 0, 0}},
      {"botpose_tagcount", static_cast<int64_t>(1)},
      {"botpose_avgdist", 2.0},
      {"botpose_avgarea", 1.0},
      {"Fiducial", MakeList({MakeMap({{"fID", static_cast<int64_t>(7)},
                                      {"fielded", true},
                                      {"ambig", 0.1}})})},
  }));
  LimelightResults results = Limelight::Decode(encoded, 100'000'000);
  PoseEstimate estimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, results);
  camera.LogTelemetry();
  nt.FlushLocal();

  std::vector<wpi::math::Pose3d> published = cameraPoseSub.Get();
  CHECK(estimate.IsValid());
  REQUIRE(1u == published.size());
  CHECK(published[0].X().value() == Catch::Approx(1.0).margin(1e-9));
  CHECK(published[0].Y().value() == Catch::Approx(2.3).margin(1e-9));
  CHECK(published[0].Z().value() == Catch::Approx(0.5).margin(1e-9));
  CHECK(published[0].Rotation().Z().value() ==
        Catch::Approx(std::numbers::pi / 2.0).margin(1e-9));

  std::vector<uint8_t> pitched = Encode(MakeMap({
      {"v", true},
      {"fidx", static_cast<int64_t>(51)},
      {"tl", 10.0},
      {"cl", 5.0},
      {"botpose_orb_wpiblue", std::vector<double>{1, 2, 0.4, 0, 30, 0}},
      {"t6c_rs", std::vector<double>{0.3, 0.0, 0.5, 0, 0, 0}},
      {"botpose_tagcount", static_cast<int64_t>(1)},
      {"botpose_avgdist", 2.0},
      {"botpose_avgarea", 1.0},
      {"Fiducial", MakeList({MakeMap({{"fID", static_cast<int64_t>(7)},
                                      {"fielded", true},
                                      {"ambig", 0.1}})})},
  }));
  LimelightResults pitchedResults = Limelight::Decode(pitched, 200'000'000);
  PoseEstimate pitchedEstimate =
      camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE, pitchedResults);
  camera.LogTelemetry();
  nt.FlushLocal();

  std::vector<wpi::math::Pose3d> pitchedPublished = cameraPoseSub.Get();
  double pitchRad = 30.0 * std::numbers::pi / 180.0;
  CHECK(pitchedEstimate.IsValid());
  REQUIRE(1u == pitchedPublished.size());
  CHECK(pitchedPublished[0].X().value() ==
        Catch::Approx(1.0 + 0.3 * std::cos(pitchRad) + 0.5 * std::sin(pitchRad))
            .margin(1e-9));
  CHECK(pitchedPublished[0].Y().value() == Catch::Approx(2.0).margin(1e-9));
  CHECK(pitchedPublished[0].Z().value() ==
        Catch::Approx(0.4 - 0.3 * std::sin(pitchRad) + 0.5 * std::cos(pitchRad))
            .margin(1e-9));
  CHECK(pitchedPublished[0].Rotation().Y().value() ==
        Catch::Approx(pitchRad).margin(1e-9));
}

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.TypeOutsideTheEnumGivesARejectedEstimate",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  Limelight camera{name};
  LimelightResults results =
      Limelight::Decode(Frame(60, true, 0.1), 100'000'000);

  PoseEstimate below =
      camera.GetPoseEstimate(static_cast<PoseEstimateType>(-1), results);
  PoseEstimate above =
      camera.GetPoseEstimate(static_cast<PoseEstimateType>(40), results);

  CHECK_FALSE(below.IsValid());
  CHECK(PoseEstimateConfig::REJECT_MISSING_POSE == below.rejectionFlags);
  CHECK_FALSE(above.IsValid());
  CHECK(PoseEstimateConfig::REJECT_MISSING_POSE == above.rejectionFlags);
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest."
                 "ReadsDoNotAutoLogAndLogTelemetryUsesConfiguredPath",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> defaultTable =
      nt.GetTable("/Telemetry/limelight/" + name);
  std::shared_ptr<wpi::nt::NetworkTable> customTable =
      nt.GetTable("/Telemetry/vision/" + name);
  std::shared_ptr<wpi::nt::NetworkTable> manualTable =
      nt.GetTable("/Telemetry/manual/" + name);

  Limelight camera{name};
  CHECK_THROWS_AS(camera.WithTelemetryPath(""), std::invalid_argument);
  camera.WithTelemetryPath("vision/" + name);
  wpi::nt::RawPublisher publisher = Publisher(nt, name);
  publisher.Set(Frame(1, true, 0.1), wpi::nt::Now());
  nt.FlushLocal();

  std::vector<PoseEstimate> estimates =
      camera.ReadPoseEstimateQueue(PoseEstimateType::MT2_WPIBLUE);
  CHECK(Status::OK == camera.GetStatus());
  nt.FlushLocal();
  REQUIRE(1u == estimates.size());
  CHECK(estimates[0].IsValid());
  CHECK_FALSE(defaultTable->GetTopic("status").Exists());
  CHECK_FALSE(customTable->GetTopic("status").Exists());

  wpi::telemetry::Log("manual/" + name, camera);
  nt.FlushLocal();
  CHECK("OK" == manualTable->GetEntry("status").GetString(""));
  CHECK(
      1 ==
      manualTable->GetSubTable("counts")->GetEntry("accepted").GetInteger(-1));

  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK("OK" == customTable->GetEntry("status").GetString(""));
  CHECK_FALSE(defaultTable->GetTopic("status").Exists());
}

TEST_CASE_METHOD(
    LimelightTest,
    "LimelightNetworkTablesTest.LogTelemetryRefreshesHealthAndClearsStale",
    "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> telemetryTable =
      nt.GetTable("/Telemetry/limelight/" + name);
  std::shared_ptr<wpi::nt::NetworkTable> poseTable =
      telemetryTable->GetSubTable("MT2_WPIBLUE");
  wpi::nt::StructArraySubscriber<wpi::math::Pose2d> acceptedSub =
      poseTable->GetStructArrayTopic<wpi::math::Pose2d>("accepted")
          .Subscribe({});

  Limelight camera{name};
  camera.WithStaleFrameThreshold(1.0_s);
  wpi::nt::RawPublisher publisher = Publisher(nt, name);
  publisher.Set(Frame(1, true, 0.1), wpi::nt::Now());
  nt.FlushLocal();

  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK("OK" == telemetryTable->GetEntry("status").GetString(""));
  CHECK(telemetryTable->GetEntry("connected").GetBoolean(false));

  std::vector<PoseEstimate> estimates =
      camera.ReadAcceptedPoseEstimates(PoseEstimateType::MT2_WPIBLUE);
  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK(1u == estimates.size());
  CHECK(1u == acceptedSub.Get().size());

  camera.WithStaleFrameThreshold(0.01_s);
  wpi::sim::StepTiming(25_ms);
  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK("STALE" == telemetryTable->GetEntry("status").GetString(""));
  CHECK_FALSE(telemetryTable->GetEntry("connected").GetBoolean(true));
  CHECK(acceptedSub.Get().empty());
}

TEST_CASE_METHOD(LimelightTest,
                 "LimelightNetworkTablesTest.LivePoseSlotsExpireIndependently",
                 "[LimelightNetworkTablesTest]") {
  std::string name = CameraName();
  wpi::nt::NetworkTableInstance nt =
      wpi::nt::NetworkTableInstance::GetDefault();
  ScopedTelemetryBackend backend{nt};
  std::shared_ptr<wpi::nt::NetworkTable> telemetryTable =
      nt.GetTable("/Telemetry/limelight/" + name);
  wpi::nt::StructArraySubscriber<wpi::math::Pose2d> mt1Sub =
      telemetryTable->GetSubTable("MT1_WPIBLUE")
          ->GetStructArrayTopic<wpi::math::Pose2d>("accepted")
          .Subscribe({});
  wpi::nt::StructArraySubscriber<wpi::math::Pose2d> mt2Sub =
      telemetryTable->GetSubTable("MT2_WPIBLUE")
          ->GetStructArrayTopic<wpi::math::Pose2d>("accepted")
          .Subscribe({});

  Limelight camera{name};
  camera.WithStaleFrameThreshold(1.0_s);
  wpi::nt::RawPublisher publisher = Publisher(nt, name);
  publisher.Set(Frame(1, true, 0.1), wpi::nt::Now() - 200'000'000);
  nt.FlushLocal();

  CHECK(camera.GetPoseEstimate(PoseEstimateType::MT1_WPIBLUE).IsValid());
  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK(1u == mt1Sub.Get().size());

  camera.WithStaleFrameThreshold(0.1_s);
  publisher.Set(Frame(2, true, 0.1), wpi::nt::Now());
  nt.FlushLocal();

  CHECK(camera.GetPoseEstimate(PoseEstimateType::MT2_WPIBLUE).IsValid());
  camera.LogTelemetry();
  nt.FlushLocal();
  CHECK("OK" == telemetryTable->GetEntry("status").GetString(""));
  CHECK(mt1Sub.Get().empty());
  CHECK(1u == mt2Sub.Get().size());
}
