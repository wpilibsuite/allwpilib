// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/Limelight.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "detail/Decode.hpp"
#include "detail/Loaders.hpp"
#include "detail/MsgPackReader.hpp"
#include "detail/PoseCountsTelemetry.hpp"
#include "detail/PoseEstimateTypeUtil.hpp"
#include "detail/PoseTelemetry.hpp"
#include "wpi/datalog/DataLog.hpp"
#include "wpi/nt/BooleanTopic.hpp"
#include "wpi/nt/DoubleArrayTopic.hpp"
#include "wpi/nt/DoubleTopic.hpp"
#include "wpi/nt/IntegerTopic.hpp"
#include "wpi/nt/NetworkTable.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"
#include "wpi/nt/StringTopic.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/system/DataLogManager.hpp"
#include "wpi/system/Errors.hpp"
#include "wpi/util/UsageReporting.hpp"

namespace wpi::limelight {

static_assert(Limelight::MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES ==
              detail::kMaxPipelineConfigurationOverrideBytes);
static_assert(Limelight::MAX_SHARED_MAP_BYTES == detail::kMaxSharedMapBytes);

namespace detail {

const std::array<double, kPoseArrayLength>& ReportedStdDevs(
    const LimelightResults& results, PoseEstimateType type) {
  switch (type) {
    case PoseEstimateType::MT1_WPIBLUE:
    case PoseEstimateType::MT1_WPIRED:
    case PoseEstimateType::MT1_CENTERED:
      return results.stdDevsMT1;
    case PoseEstimateType::MT2_WPIBLUE:
    case PoseEstimateType::MT2_WPIRED:
    case PoseEstimateType::MT2_CENTERED:
    default:
      return results.stdDevsMT2;
  }
}

// Uses raw NT_Publisher handles so static caches have trivial destructors;
// kept lazy so map_set is only published when SetSharedMap() is called.
NT_Publisher SharedPublisher(NT_Publisher& cached, std::string_view topicName,
                             NT_Type type, std::string_view typeStr) {
  NT_Topic topic = wpi::nt::NetworkTableInstance::GetDefault()
                       .GetTable("limelightshared")
                       ->GetTopic(topicName)
                       .GetHandle();
  if (cached == 0 || wpi::nt::GetTopicFromHandle(cached) != topic) {
    cached = wpi::nt::Publish(topic, type, typeStr);
  }
  return cached;
}

NT_Publisher SharedMapPublisher() {
  static std::mutex mutex;
  static NT_Publisher pub = 0;
  std::scoped_lock lock{mutex};
  return SharedPublisher(pub, "map_set", NT_STRING, "string");
}

NT_Publisher SharedOrientationPublisher() {
  static std::mutex mutex;
  static NT_Publisher pub = 0;
  std::scoped_lock lock{mutex};
  return SharedPublisher(pub, "robot_orientation_set", NT_DOUBLE_ARRAY,
                         "double[]");
}

int CountFieldedFiducials(const std::vector<FiducialTarget>& fiducials) {
  int count = 0;
  for (const FiducialTarget& fiducial : fiducials) {
    if (fiducial.fielded) {
      count++;
    }
  }
  return count;
}

bool IsUsableStdDev(double value) {
  return std::isfinite(value) && value > 0;
}

bool HasNonfiniteData(const PoseEstimate& estimate) {
  if (!(std::isfinite(estimate.pose.X().value()) &&
        std::isfinite(estimate.pose.Y().value()) &&
        std::isfinite(estimate.pose.Rotation().Radians().value()) &&
        std::isfinite(estimate.timestamp.value()) &&
        std::isfinite(estimate.latency.value()) &&
        std::isfinite(estimate.avgTagDistance.value()) &&
        std::isfinite(estimate.avgTagAreaPercent) &&
        IsUsableStdDev(estimate.stdDevs[0]) &&
        IsUsableStdDev(estimate.stdDevs[1]) &&
        IsUsableStdDev(estimate.stdDevs[2]))) {
    return true;
  }
  for (const FiducialTarget& fiducial : estimate.rawFiducials) {
    if (fiducial.fielded && !std::isfinite(fiducial.ambiguity)) {
      return true;
    }
  }
  return false;
}

std::string_view StatusName(Status status) {
  switch (status) {
    case Status::OK:
      return "OK";
    case Status::NO_DATA:
      return "NO_DATA";
    case Status::STALE:
      return "STALE";
    case Status::DECODE_ERROR:
    default:
      return "DECODE_ERROR";
  }
}

std::shared_ptr<wpi::nt::NetworkTable> SharedFieldTable() {
  return wpi::nt::NetworkTableInstance::GetDefault().GetTable(
      std::string{Limelight::TELEMETRY_TABLE} + "/Field");
}

}  // namespace detail

struct Limelight::Impl {
  explicit Impl(std::string_view cameraName)
      : name(cameraName.empty() ? "limelight" : cameraName) {
    wpi::util::ReportUsage("Limelight", name);
    latestResults.fromLiveSubscriber = true;
    std::shared_ptr<wpi::nt::NetworkTable> table =
        wpi::nt::NetworkTableInstance::GetDefault().GetTable(name);
    telemetryTable = wpi::nt::NetworkTableInstance::GetDefault().GetTable(
        std::string{TELEMETRY_TABLE} + "/" + name);
    wpi::nt::PubSubOptions options;
    options.periodic = 0.005;
    options.sendAll = true;
    options.pollStorage = 20;
    resultsSubscriber =
        table->GetRawTopic("results_msgpack").Subscribe("msgpack", {}, options);
    protocolVersionSubscriber = table->GetIntegerTopic("protover").Subscribe(0);
    pipelinePublisher = table->GetDoubleTopic("pipeline").Publish();
    codePipelinePublisher = table->GetStringTopic("codepipeline_set").Publish();
    codePipelineEnablePublisher =
        table->GetIntegerTopic("codepipeline_enable_set").Publish();
    priorityIdPublisher = table->GetDoubleTopic("priorityid").Publish();
    ledModePublisher = table->GetDoubleTopic("ledMode").Publish();
    cropPublisher = table->GetDoubleArrayTopic("crop").Publish();
    keystonePublisher = table->GetDoubleArrayTopic("keystone_set").Publish();
    fiducialOffsetPublisher =
        table->GetDoubleArrayTopic("fiducial_offset_set").Publish();
    robotOrientationPublisher =
        table->GetDoubleArrayTopic("robot_orientation_set").Publish();
    ignoreSharedOrientationPublisher =
        table->GetIntegerTopic("robot_orientation_ignoreshared_set").Publish();
    imuModePublisher = table->GetDoubleTopic("imumode_set").Publish();
    imuAssistAlphaPublisher =
        table->GetDoubleTopic("imuassistalpha_set").Publish();
    throttlePublisher = table->GetDoubleTopic("throttle_set").Publish();
    fiducialIdFiltersPublisher =
        table->GetDoubleArrayTopic("fiducial_id_filters_set").Publish();
    fiducialDownscalePublisher =
        table->GetDoubleTopic("fiducial_downscale_set").Publish();
    cameraPosePublisher =
        table->GetDoubleArrayTopic("camerapose_robotspace_set").Publish();
    llrobotPublisher = table->GetDoubleArrayTopic("llrobot").Publish();
    rewindEnablePublisher =
        table->GetDoubleTopic("rewind_enable_set").Publish();
    snapshotEntry = table->GetDoubleTopic("snapshot").GetEntry(0);
    resetCounterEntry = table->GetDoubleTopic("reset_counter_set").GetEntry(0);
    captureRewindEntry =
        table->GetDoubleArrayTopic("capture_rewind").GetEntry({});
  }

  static const std::array<double, kPoseArrayLength>& PoseArray(
      const LimelightResults& results, PoseEstimateType type) {
    switch (type) {
      case PoseEstimateType::MT1_WPIBLUE:
        return results.robotPoseMT1WpiBlue;
      case PoseEstimateType::MT1_WPIRED:
        return results.robotPoseMT1WpiRed;
      case PoseEstimateType::MT1_CENTERED:
        return results.robotPoseMT1;
      case PoseEstimateType::MT2_WPIBLUE:
        return results.robotPoseMT2WpiBlue;
      case PoseEstimateType::MT2_WPIRED:
        return results.robotPoseMT2WpiRed;
      case PoseEstimateType::MT2_CENTERED:
      default:
        return results.robotPoseMT2;
    }
  }

  static LimelightResults DecodeFrame(std::span<const uint8_t> envelope,
                                      int64_t receiveTimestampNanos) {
    LimelightResults results = Decode(envelope, receiveTimestampNanos);
    results.fromLiveSubscriber = true;
    return results;
  }

  void WarnIfProtocolNewer() {
    int64_t version = protocolVersionSubscriber.Get();
    if (version > SUPPORTED_PROTOCOL_VERSION && !protocolWarningPrinted) {
      protocolWarningPrinted = true;
      WPILIB_ReportWarning(
          "Limelight - {}: camera protocol version {} is newer than this "
          "library supports ({}). Update the Limelight library. Results may be "
          "missing or wrong.",
          name, version, SUPPORTED_PROTOCOL_VERSION);
    }
  }

  const LimelightResults& LatestResults() {
    WarnIfProtocolNewer();
    wpi::nt::TimestampedRaw raw = resultsSubscriber.GetAtomic();
    if (raw.time != lastDecodedTimestamp && !raw.value.empty()) {
      latestResults = DecodeFrame(raw.value, raw.time);
      lastDecodedTimestamp = raw.time;
    }
    PublishHealthTelemetry();
    return latestResults;
  }

  Status ComputeStatus() const {
    if (latestResults.receiveTimestamp.value() == 0) {
      return Status::NO_DATA;
    }
    if (latestResults.GetAge().value() > staleFrameSeconds) {
      return Status::STALE;
    }
    if (!latestResults.error.empty()) {
      return Status::DECODE_ERROR;
    }
    return Status::OK;
  }

  const PoseEstimateConfig& ConfigFor(PoseEstimateType type) const {
    return detail::UsesMT2(type) ? megaTag2Config : megaTag1Config;
  }

  void UnpublishTelemetry() {
    for (std::unique_ptr<detail::PoseTelemetry>& telemetry : poseTelemetry) {
      telemetry.reset();
    }
    poseCountsTelemetry.reset();
    fieldTypeTelemetry.reset();
    connectedTelemetry.reset();
    customCalibrationTelemetry.reset();
    statusTelemetry.reset();
    connectedLogTelemetry.reset();
    customCalibrationLogTelemetry.reset();
    statusLogTelemetry.reset();
  }

  wpi::log::DataLog& ResolveDataLog() {
    return telemetryLog ? *telemetryLog : wpi::DataLogManager::GetLog();
  }

  void PublishPoseTelemetry(const PoseEstimate& estimate,
                            const LimelightResults& results) {
    if (telemetryMode == TelemetryMode::OFF) {
      return;
    }
    if (results.fromLiveSubscriber &&
        (results.receiveTimestamp.value() == 0 ||
         results.GetAge().value() > staleFrameSeconds ||
         !results.error.empty())) {
      PublishHealthTelemetry();
      return;
    }
    size_t i = static_cast<size_t>(estimate.type);
    if (i >= kPoseEstimateTypeCount) {
      return;
    }
    if (!poseTelemetry[i]) {
      if (telemetryMode == TelemetryMode::LOG_AND_BROADCAST) {
        std::shared_ptr<wpi::nt::NetworkTable> fieldTable =
            detail::SharedFieldTable();
        if (!fieldTypeTelemetry) {
          fieldTypeTelemetry = fieldTable->GetStringTopic(".type").Publish();
          fieldTypeTelemetry->Set("Field2d");
        }
        poseTelemetry[i] = std::make_unique<detail::PoseTelemetry>(
            *telemetryTable, *fieldTable, name, estimate.type);
      } else {
        poseTelemetry[i] = std::make_unique<detail::PoseTelemetry>(
            ResolveDataLog(), TELEMETRY_TABLE, name, estimate.type);
      }
    }
    poseTelemetry[i]->Publish(estimate, results.cameraPoseRobotSpace);
  }

  void CountPoseEstimate(const PoseEstimate& estimate) {
    if (telemetryMode == TelemetryMode::OFF) {
      return;
    }
    if (!poseCountsTelemetry) {
      if (telemetryMode == TelemetryMode::LOG_AND_BROADCAST) {
        poseCountsTelemetry =
            std::make_unique<detail::PoseCountsTelemetry>(*telemetryTable);
      } else {
        poseCountsTelemetry = std::make_unique<detail::PoseCountsTelemetry>(
            ResolveDataLog(), TELEMETRY_TABLE, name);
      }
    }
    poseCountsTelemetry->Count(estimate);
  }

  void PublishHealthTelemetry() {
    if (telemetryMode == TelemetryMode::OFF) {
      return;
    }
    Status status = ComputeStatus();
    bool connected = status == Status::OK || status == Status::DECODE_ERROR;
    if (telemetryMode == TelemetryMode::LOG_AND_BROADCAST) {
      if (!connectedTelemetry) {
        connectedTelemetry =
            telemetryTable->GetBooleanTopic("connected").Publish();
        customCalibrationTelemetry =
            telemetryTable->GetBooleanTopic("customCalibration").Publish();
        statusTelemetry = telemetryTable->GetStringTopic("status").Publish();
      }
      connectedTelemetry->Set(connected);
      customCalibrationTelemetry->Set(
          latestResults.intrinsics.customCalibration);
      statusTelemetry->Set(detail::StatusName(status));
    } else {
      if (!connectedLogTelemetry) {
        wpi::log::DataLog& log = ResolveDataLog();
        std::string prefix =
            "/" + std::string{TELEMETRY_TABLE} + "/" + name + "/";
        connectedLogTelemetry.emplace(log, prefix + "connected");
        customCalibrationLogTelemetry.emplace(log,
                                              prefix + "customCalibration");
        statusLogTelemetry.emplace(log, prefix + "status");
      }
      connectedLogTelemetry->Update(connected);
      customCalibrationLogTelemetry->Update(
          latestResults.intrinsics.customCalibration);
      statusLogTelemetry->Update(detail::StatusName(status));
    }
    if (status != Status::OK) {
      for (std::unique_ptr<detail::PoseTelemetry>& telemetry : poseTelemetry) {
        if (telemetry) {
          telemetry->Clear();
        }
      }
    }
  }

  std::string name;
  std::shared_ptr<wpi::nt::NetworkTable> telemetryTable;
  wpi::nt::RawSubscriber resultsSubscriber;
  wpi::nt::IntegerSubscriber protocolVersionSubscriber;

  wpi::nt::DoublePublisher pipelinePublisher;
  wpi::nt::StringPublisher codePipelinePublisher;
  wpi::nt::IntegerPublisher codePipelineEnablePublisher;
  wpi::nt::DoublePublisher priorityIdPublisher;
  wpi::nt::DoublePublisher ledModePublisher;
  wpi::nt::DoubleArrayPublisher cropPublisher;
  wpi::nt::DoubleArrayPublisher keystonePublisher;
  wpi::nt::DoubleArrayPublisher fiducialOffsetPublisher;
  wpi::nt::DoubleArrayPublisher robotOrientationPublisher;
  wpi::nt::IntegerPublisher ignoreSharedOrientationPublisher;
  wpi::nt::DoublePublisher imuModePublisher;
  wpi::nt::DoublePublisher imuAssistAlphaPublisher;
  wpi::nt::DoublePublisher throttlePublisher;
  wpi::nt::DoubleArrayPublisher fiducialIdFiltersPublisher;
  wpi::nt::DoublePublisher fiducialDownscalePublisher;
  wpi::nt::DoubleArrayPublisher cameraPosePublisher;
  wpi::nt::DoubleArrayPublisher llrobotPublisher;
  wpi::nt::DoublePublisher rewindEnablePublisher;
  wpi::nt::DoubleEntry snapshotEntry;
  wpi::nt::DoubleEntry resetCounterEntry;
  wpi::nt::DoubleArrayEntry captureRewindEntry;

  LimelightResults latestResults;
  int64_t lastDecodedTimestamp = -1;

  double staleFrameSeconds = STALE_FRAME_SECONDS.value();
  bool protocolWarningPrinted = false;

  PoseEstimateConfig megaTag1Config = PoseEstimateConfig::DefaultMT1();
  PoseEstimateConfig megaTag2Config = PoseEstimateConfig::DefaultMT2();
  TelemetryMode telemetryMode = TelemetryMode::LOG_AND_BROADCAST;
  wpi::log::DataLog* telemetryLog = nullptr;
  std::array<std::unique_ptr<detail::PoseTelemetry>, kPoseEstimateTypeCount>
      poseTelemetry;
  std::unique_ptr<detail::PoseCountsTelemetry> poseCountsTelemetry;
  std::optional<wpi::nt::StringPublisher> fieldTypeTelemetry;
  std::optional<wpi::nt::BooleanPublisher> connectedTelemetry;
  std::optional<wpi::nt::BooleanPublisher> customCalibrationTelemetry;
  std::optional<wpi::nt::StringPublisher> statusTelemetry;
  std::optional<wpi::log::BooleanLogEntry> connectedLogTelemetry;
  std::optional<wpi::log::BooleanLogEntry> customCalibrationLogTelemetry;
  std::optional<wpi::log::StringLogEntry> statusLogTelemetry;
};

Limelight::Limelight() : Limelight("limelight") {}

Limelight::Limelight(std::string_view name)
    : m_impl(std::make_unique<Impl>(name)) {}

Limelight::Limelight(std::string_view name,
                     const wpi::math::Pose3d& cameraPoseRobotSpace)
    : Limelight(name) {
  SetCameraPoseRobotSpaceOverride(cameraPoseRobotSpace, true);
}

Limelight::Limelight(std::string_view name, wpi::units::meter_t forward,
                     wpi::units::meter_t left, wpi::units::meter_t up,
                     wpi::units::degree_t roll, wpi::units::degree_t pitch,
                     wpi::units::degree_t yaw)
    : Limelight(name) {
  SetCameraPoseRobotSpaceOverride(forward, left, up, roll, pitch, yaw, true);
}

Limelight::Limelight(Limelight&&) noexcept = default;
Limelight& Limelight::operator=(Limelight&&) noexcept = default;
Limelight::~Limelight() = default;

Limelight& Limelight::WithStaleFrameThreshold(wpi::units::second_t seconds) {
  m_impl->staleFrameSeconds = std::max(0.01, seconds.value());
  return *this;
}

Limelight& Limelight::WithPoseEstimateConfigMT1(
    const PoseEstimateConfig& config) {
  m_impl->megaTag1Config = config;
  return *this;
}

Limelight& Limelight::WithPoseEstimateConfigMT2(
    const PoseEstimateConfig& config) {
  m_impl->megaTag2Config = config;
  return *this;
}

Limelight& Limelight::WithTelemetry(TelemetryMode mode) {
  if (mode != m_impl->telemetryMode ||
      (mode == TelemetryMode::LOG_ONLY && m_impl->telemetryLog != nullptr)) {
    m_impl->UnpublishTelemetry();
  }
  m_impl->telemetryMode = mode;
  m_impl->telemetryLog = nullptr;
  return *this;
}

Limelight& Limelight::WithTelemetry(wpi::log::DataLog& log) {
  m_impl->UnpublishTelemetry();
  m_impl->telemetryMode = TelemetryMode::LOG_ONLY;
  m_impl->telemetryLog = &log;
  return *this;
}

const std::string& Limelight::GetName() const {
  return m_impl->name;
}

int Limelight::GetProtocolVersion() const {
  return static_cast<int>(m_impl->protocolVersionSubscriber.Get());
}

LimelightResults Limelight::GetLatestResults() const {
  return m_impl->LatestResults();
}

LimelightResults Limelight::Decode(std::span<const uint8_t> envelope) {
  LimelightResults results;
  auto start = std::chrono::steady_clock::now();
  try {
    detail::MsgPackReader reader{envelope};
    detail::Decoder::DecodeResults(reader, results);
  } catch (const std::exception& e) {
    results = LimelightResults{};
    results.error = std::string{"llmsgpack decode error: "} + e.what();
  }
  results.parseLatency =
      wpi::units::millisecond_t{std::chrono::duration<double, std::milli>(
                                    std::chrono::steady_clock::now() - start)
                                    .count()};
  return results;
}

LimelightResults Limelight::Decode(std::span<const uint8_t> envelope,
                                   int64_t receiveTimestampNanos) {
  LimelightResults results = Decode(envelope);
  results.receiveTimestamp =
      wpi::units::second_t{receiveTimestampNanos / NT_TICKS_PER_SECOND};
  return results;
}

Status Limelight::GetStatus() const {
  m_impl->LatestResults();
  return m_impl->ComputeStatus();
}

bool Limelight::IsConnected() const {
  Status status = GetStatus();
  return status == Status::OK || status == Status::DECODE_ERROR;
}

bool Limelight::HasTarget() const {
  const LimelightResults& results = m_impl->LatestResults();
  return m_impl->ComputeStatus() == Status::OK && results.valid;
}

wpi::units::degree_t Limelight::GetTX() const {
  return m_impl->LatestResults().tx;
}

wpi::units::degree_t Limelight::GetTY() const {
  return m_impl->LatestResults().ty;
}

wpi::units::degree_t Limelight::GetTXNoCrosshair() const {
  return m_impl->LatestResults().txNoCrosshair;
}

wpi::units::degree_t Limelight::GetTYNoCrosshair() const {
  return m_impl->LatestResults().tyNoCrosshair;
}

double Limelight::GetTargetAreaPercent() const {
  return m_impl->LatestResults().targetAreaPercent;
}

wpi::units::meter_t Limelight::GetTargetDistance() const {
  return m_impl->LatestResults().targetDistance;
}

int Limelight::GetPrimaryTagId() const {
  return m_impl->LatestResults().GetPrimaryTagId();
}

int Limelight::GetTargetCount() const {
  return m_impl->LatestResults().GetTargetCount();
}

int Limelight::GetCurrentPipelineIndex() const {
  double index = m_impl->LatestResults().pipelineIndex;
  return std::isfinite(index) ? static_cast<int>(index) : 0;
}

std::string Limelight::GetCurrentPipelineType() const {
  return m_impl->LatestResults().pipelineType;
}

wpi::units::millisecond_t Limelight::GetTargetingLatency() const {
  return m_impl->LatestResults().targetingLatency;
}

wpi::units::millisecond_t Limelight::GetCaptureLatency() const {
  return m_impl->LatestResults().captureLatency;
}

IMUData Limelight::GetIMUData() const {
  return m_impl->LatestResults().imu;
}

double Limelight::GetFPS() const {
  return m_impl->LatestResults().hardware.fps;
}

HardwareData Limelight::GetHardwareData() const {
  return m_impl->LatestResults().hardware;
}

CameraIntrinsics Limelight::GetCameraIntrinsics() const {
  return m_impl->LatestResults().intrinsics;
}

bool Limelight::IsUsingCustomCalibration() const {
  return m_impl->LatestResults().intrinsics.customCalibration;
}

std::vector<double> Limelight::GetPythonScriptData() const {
  return m_impl->LatestResults().pythonOutput;
}

PoseEstimate Limelight::GetPoseEstimate(PoseEstimateType type) const {
  return GetPoseEstimate(type, m_impl->LatestResults());
}

std::vector<LimelightResults> Limelight::ReadResultsQueue() {
  m_impl->WarnIfProtocolNewer();
  std::vector<wpi::nt::TimestampedRaw> frames =
      m_impl->resultsSubscriber.ReadQueue();
  std::vector<LimelightResults> out;
  out.reserve(frames.size());
  for (const wpi::nt::TimestampedRaw& frame : frames) {
    if (frame.value.empty()) {
      continue;
    }
    out.push_back(Impl::DecodeFrame(frame.value, frame.time));
    m_impl->lastDecodedTimestamp = frame.time;
  }
  if (!out.empty()) {
    m_impl->latestResults = out.back();
  }
  m_impl->PublishHealthTelemetry();
  return out;
}

std::vector<PoseEstimate> Limelight::ReadPoseEstimateQueue(
    PoseEstimateType type) {
  std::vector<LimelightResults> frames = ReadResultsQueue();
  std::vector<PoseEstimate> out;
  out.reserve(frames.size());
  for (const LimelightResults& frame : frames) {
    out.push_back(GetPoseEstimate(type, frame));
    m_impl->CountPoseEstimate(out.back());
  }
  return out;
}

std::vector<PoseEstimate> Limelight::ReadAcceptedPoseEstimates(
    PoseEstimateType type) {
  std::vector<PoseEstimate> out = ReadPoseEstimateQueue(type);
  std::erase_if(
      out, [](const PoseEstimate& estimate) { return !estimate.IsValid(); });
  return out;
}

wpi::nt::TimestampedRaw Limelight::GetLatestRawFrame() const {
  m_impl->WarnIfProtocolNewer();
  return m_impl->resultsSubscriber.GetAtomic();
}

std::vector<wpi::nt::TimestampedRaw> Limelight::ReadRawFrameQueue() {
  m_impl->WarnIfProtocolNewer();
  return m_impl->resultsSubscriber.ReadQueue();
}

wpi::math::Pose3d Limelight::GetRobotPose(PoseEstimateType type) const {
  return m_impl->LatestResults().GetRobotPose(type);
}

wpi::math::Pose3d Limelight::GetCameraPoseRobotSpace() const {
  return ToPose3d(m_impl->LatestResults().cameraPoseRobotSpace);
}

PoseEstimate Limelight::GetPoseEstimate(PoseEstimateType type,
                                        const LimelightResults& results) const {
  PoseEstimate estimate;
  estimate.type = type;
  if (static_cast<size_t>(type) >= kPoseEstimateTypeCount) {
    // An enum value outside the known set has no pose array. Reject it here
    // so nothing downstream indexes by type.
    estimate.rejectionFlags = PoseEstimateConfig::REJECT_MISSING_POSE;
    return estimate;
  }
  const std::array<double, kPoseArrayLength>& poseArray =
      Impl::PoseArray(results, type);

  estimate.frameIndex = results.frameIndex;
  estimate.latency = results.captureLatency + results.targetingLatency;
  estimate.timestamp = results.receiveTimestamp - estimate.latency;
  estimate.reportedTagCount = results.reportedTagCount;
  estimate.fieldedTagCount =
      detail::CountFieldedFiducials(results.fiducialTargets);
  estimate.tagSpan = results.tagSpan;
  estimate.avgTagDistance = results.avgTagDistance;
  estimate.avgTagAreaPercent = results.avgTagAreaPercent;
  estimate.reportedStdDevs = detail::ReportedStdDevs(results, type);
  estimate.rawFiducials = results.fiducialTargets;

  if (!results.error.empty()) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_DECODE_ERROR;
  }
  if (results.receiveTimestamp.value() <= 0 ||
      estimate.timestamp.value() <= 0 || results.captureLatency.value() < 0 ||
      results.targetingLatency.value() < 0) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_NO_TIMESTAMP;
  }
  if (results.fromLiveSubscriber && results.receiveTimestamp.value() > 0 &&
      results.GetAge().value() > m_impl->staleFrameSeconds) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_STALE;
  }
  if (estimate.fieldedTagCount == 0 && !estimate.rawFiducials.empty()) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_NO_FIELDED_TAGS;
  }

  // The all-zero sentinel means no estimate.
  if (poseArray[0] == 0 && poseArray[1] == 0 && poseArray[2] == 0 &&
      poseArray[3] == 0 && poseArray[4] == 0 && poseArray[5] == 0) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_MISSING_POSE;
    m_impl->PublishPoseTelemetry(estimate, results);
    return estimate;
  }

  estimate.pose = ToPose2d(poseArray);
  const PoseEstimateConfig& config = m_impl->ConfigFor(type);
  config.ApplyTo(estimate);

  if (detail::HasNonfiniteData(estimate)) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_NONFINITE;
  }
  if (estimate.fieldedTagCount > 0 && estimate.avgTagDistance.value() <= 0) {
    estimate.rejectionFlags |= PoseEstimateConfig::REJECT_BAD_METADATA;
  }
  m_impl->PublishPoseTelemetry(estimate, results);
  return estimate;
}

void Limelight::SetPipelineIndex(int pipelineIndex) {
  m_impl->pipelinePublisher.Set(std::clamp(pipelineIndex, 0, 9));
}

void Limelight::SetPipelineConfigurationOverride(
    const PipelineConfiguration& config, bool enable) {
  if (!config.IsValid()) {
    detail::WarnLoader("ignoring invalid pipeline configuration override");
    return;
  }
  m_impl->codePipelinePublisher.Set(config.m_contents);
  SetUsePipelineConfigurationOverride(enable);
  FlushNT();
}

void Limelight::ClearPipelineConfigurationOverride() {
  m_impl->codePipelinePublisher.Set("");
  SetUsePipelineConfigurationOverride(false);
  FlushNT();
}

void Limelight::SetUsePipelineConfigurationOverride(bool use) {
  m_impl->codePipelineEnablePublisher.Set(use ? 1 : 0);
}

bool Limelight::IsPipelineConfigurationOverrideEnabled() const {
  return m_impl->LatestResults().pipelineConfigurationOverrideActive;
}

PipelineConfigurationOverrideState
Limelight::GetPipelineConfigurationOverrideState() const {
  return m_impl->LatestResults().pipelineConfigurationOverrideState;
}

bool Limelight::IsSharedMapActive() const {
  return m_impl->LatestResults().sharedMapActive;
}

SharedMapState Limelight::GetSharedMapState() const {
  return m_impl->LatestResults().sharedMapState;
}

void Limelight::SetSharedMap(const FieldMap& fieldMap) {
  if (!fieldMap.IsValid()) {
    detail::WarnLoader("ignoring invalid shared field map");
    return;
  }
  wpi::nt::SetString(detail::SharedMapPublisher(), fieldMap.m_contents);
  FlushNT();
}

void Limelight::ClearSharedMap() {
  wpi::nt::SetString(detail::SharedMapPublisher(), "");
  FlushNT();
}

void Limelight::SetPriorityTagIdOverride(int id) {
  m_impl->priorityIdPublisher.Set(std::max(-1, id));
}

void Limelight::ClearPriorityTagIdOverride() {
  m_impl->priorityIdPublisher.Set(-1);
}

void Limelight::SetLEDMode(LEDMode mode) {
  m_impl->ledModePublisher.Set(static_cast<int>(mode));
}

void Limelight::SetCropWindowOverride(double cropXMin, double cropXMax,
                                      double cropYMin, double cropYMax) {
  std::array<double, 4> crop{
      std::clamp(std::min(cropXMin, cropXMax), -1.0, 1.0),
      std::clamp(std::max(cropXMin, cropXMax), -1.0, 1.0),
      std::clamp(std::min(cropYMin, cropYMax), -1.0, 1.0),
      std::clamp(std::max(cropYMin, cropYMax), -1.0, 1.0)};
  m_impl->cropPublisher.Set(crop);
}

void Limelight::ClearCropWindowOverride() {
  std::array<double, 4> full{-1, 1, -1, 1};
  m_impl->cropPublisher.Set(full);
}

void Limelight::SetKeystoneOverride(double horizontal, double vertical) {
  std::array<double, 2> keystone{std::clamp(horizontal, -0.95, 0.95),
                                 std::clamp(vertical, -0.95, 0.95)};
  m_impl->keystonePublisher.Set(keystone);
}

void Limelight::ClearKeystoneOverride() {
  std::array<double, 2> zeros{0, 0};
  m_impl->keystonePublisher.Set(zeros);
}

void Limelight::SetFiducial3DOffsetOverride(wpi::units::meter_t forward,
                                            wpi::units::meter_t left,
                                            wpi::units::meter_t up) {
  std::array<double, 3> offset{forward.value(), left.value(), up.value()};
  m_impl->fiducialOffsetPublisher.Set(offset);
}

void Limelight::SetFiducial3DOffsetOverride(
    const wpi::math::Translation3d& offset) {
  SetFiducial3DOffsetOverride(offset.X(), offset.Y(), offset.Z());
}

void Limelight::ClearFiducial3DOffsetOverride() {
  std::array<double, 3> zeros{0, 0, 0};
  m_impl->fiducialOffsetPublisher.Set(zeros);
}

void Limelight::SetRobotOrientation(wpi::units::degree_t yaw, bool flush) {
  SetRobotOrientation(
      yaw, wpi::units::degrees_per_second_t{0}, wpi::units::degree_t{0},
      wpi::units::degrees_per_second_t{0}, wpi::units::degree_t{0},
      wpi::units::degrees_per_second_t{0}, flush);
}

void Limelight::SetRobotOrientation(wpi::units::degree_t yaw,
                                    wpi::units::degrees_per_second_t yawRate,
                                    wpi::units::degree_t pitch,
                                    wpi::units::degrees_per_second_t pitchRate,
                                    wpi::units::degree_t roll,
                                    wpi::units::degrees_per_second_t rollRate,
                                    bool flush) {
  std::array<double, 6> orientation{yaw.value(),   yawRate.value(),
                                    pitch.value(), pitchRate.value(),
                                    roll.value(),  rollRate.value()};
  m_impl->ignoreSharedOrientationPublisher.Set(1);
  m_impl->robotOrientationPublisher.Set(orientation);
  if (flush) {
    FlushNT();
  }
}

void Limelight::SetUseSharedOrientation(bool useShared) {
  m_impl->ignoreSharedOrientationPublisher.Set(useShared ? 0 : 1);
}

void Limelight::SetSharedRobotOrientation(wpi::units::degree_t yaw) {
  SetSharedRobotOrientation(
      yaw, wpi::units::degrees_per_second_t{0}, wpi::units::degree_t{0},
      wpi::units::degrees_per_second_t{0}, wpi::units::degree_t{0},
      wpi::units::degrees_per_second_t{0});
}

void Limelight::SetSharedRobotOrientation(const wpi::math::Rotation2d& yaw) {
  SetSharedRobotOrientation(yaw.Degrees());
}

void Limelight::SetSharedRobotOrientation(
    wpi::units::degree_t yaw, wpi::units::degrees_per_second_t yawRate,
    wpi::units::degree_t pitch, wpi::units::degrees_per_second_t pitchRate,
    wpi::units::degree_t roll, wpi::units::degrees_per_second_t rollRate) {
  std::array<double, 6> orientation{yaw.value(),   yawRate.value(),
                                    pitch.value(), pitchRate.value(),
                                    roll.value(),  rollRate.value()};
  wpi::nt::SetDoubleArray(detail::SharedOrientationPublisher(), orientation);
  FlushNT();
}

void Limelight::SetIMUMode(IMUMode mode) {
  if (mode == IMUMode::UNKNOWN) {
    return;
  }
  m_impl->imuModePublisher.Set(static_cast<int>(mode));
}

void Limelight::SetIMUAssistAlpha(double alpha) {
  m_impl->imuAssistAlphaPublisher.Set(std::clamp(alpha, 0.0001, 1.0));
}

void Limelight::SetThrottle(int throttle) {
  m_impl->throttlePublisher.Set(std::max(0, throttle));
}

void Limelight::SetFiducialIdFiltersOverride(std::span<const int> validIDs) {
  std::vector<double> validIDsDouble;
  validIDsDouble.reserve(validIDs.size());
  for (int id : validIDs) {
    if (id >= 0) {
      validIDsDouble.push_back(id);
    }
  }
  m_impl->fiducialIdFiltersPublisher.Set(validIDsDouble);
}

void Limelight::ClearFiducialIdFiltersOverride() {
  m_impl->fiducialIdFiltersPublisher.Set({});
}

void Limelight::SetFiducialDownscalingOverride(DownscaleOverride downscale) {
  m_impl->fiducialDownscalePublisher.Set(static_cast<int>(downscale));
}

void Limelight::ClearFiducialDownscalingOverride() {
  SetFiducialDownscalingOverride(DownscaleOverride::PIPELINE_CONTROL);
}

void Limelight::SetCameraPoseRobotSpaceOverride(
    wpi::units::meter_t forward, wpi::units::meter_t left,
    wpi::units::meter_t up, wpi::units::degree_t roll,
    wpi::units::degree_t pitch, wpi::units::degree_t yaw, bool flush) {
  std::array<double, 6> pose{forward.value(), left.value(),  up.value(),
                             roll.value(),    pitch.value(), yaw.value()};
  m_impl->cameraPosePublisher.Set(pose);
  if (flush) {
    FlushNT();
  }
}

void Limelight::SetCameraPoseRobotSpaceOverride(
    const wpi::math::Pose3d& cameraPoseRobotSpace, bool flush) {
  SetCameraPoseRobotSpaceOverride(
      cameraPoseRobotSpace.X(), cameraPoseRobotSpace.Y(),
      cameraPoseRobotSpace.Z(), cameraPoseRobotSpace.Rotation().X(),
      cameraPoseRobotSpace.Rotation().Y(), cameraPoseRobotSpace.Rotation().Z(),
      flush);
}

void Limelight::ClearCameraPoseRobotSpaceOverride() {
  std::array<double, 6> zeros{0, 0, 0, 0, 0, 0};
  m_impl->cameraPosePublisher.Set(zeros);
  FlushNT();
}

void Limelight::SetPythonScriptData(
    std::span<const double> outgoingPythonData) {
  m_impl->llrobotPublisher.Set(outgoingPythonData);
}

void Limelight::TriggerSnapshot() {
  m_impl->snapshotEntry.Set(m_impl->snapshotEntry.Get() + 1);
}

void Limelight::ResetCounter() {
  m_impl->resetCounterEntry.Set(m_impl->resetCounterEntry.Get() + 1);
}

void Limelight::SetRewindEnabled(bool enabled) {
  m_impl->rewindEnablePublisher.Set(enabled ? 1 : 0);
}

void Limelight::TriggerRewindCapture(wpi::units::second_t duration) {
  std::vector<double> current = m_impl->captureRewindEntry.Get();
  double counter = current.empty() ? 0.0 : current[0];
  std::array<double, 2> capture{counter + 1,
                                std::clamp(duration.value(), 1.0, 165.0)};
  m_impl->captureRewindEntry.Set(capture);
}

void Limelight::FlushNT() {
  wpi::nt::NetworkTableInstance::GetDefault().Flush();
}

}  // namespace wpi::limelight
