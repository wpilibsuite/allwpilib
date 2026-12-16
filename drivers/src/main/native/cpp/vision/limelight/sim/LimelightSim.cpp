// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/drivers/vision/limelight/sim/LimelightSim.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "detail/MsgPackWriter.hpp"
#include "detail/SimCamera.hpp"
#include "detail/SimFieldMap.hpp"
#include "detail/SimPipeline.hpp"
#include "wpi/drivers/vision/limelight/LimelightResults.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/math/linalg/EigenCore.hpp"
#include "wpi/nt/DoubleArrayTopic.hpp"
#include "wpi/nt/DoubleTopic.hpp"
#include "wpi/nt/IntegerTopic.hpp"
#include "wpi/nt/NetworkTable.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"
#include "wpi/nt/RawTopic.hpp"
#include "wpi/nt/StringTopic.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/system/Errors.hpp"
#include "wpi/telemetry/Telemetry.hpp"
#include "wpi/telemetry/TelemetryTable.hpp"

namespace wpi::limelight::sim {

struct LimelightSim::Impl {
  static constexpr double kTagHalfSizeFallback = 0.1651 / 2.0;
  static constexpr double kAmbiguityGain = 0.35;
  static constexpr double kFlipThreshold = 0.2;
  static constexpr int kFlipHoldMinFrames = 5;
  static constexpr int kFlipHoldMaxFrames = 25;
  static constexpr double kAngleNoisePerPixel = 0.05;
  static constexpr double kRangeGain = std::numbers::sqrt2;
  static constexpr double kMt2NoiseFactor = 0.5;
  static constexpr double kPoseHistoryWindowSeconds = 0.5;
  static constexpr size_t kMaxPoseHistory = 100;
  static constexpr double kRadToDeg = 180.0 / std::numbers::pi;
  static constexpr double kDegToRad = std::numbers::pi / 180.0;

  struct PoseSample {
    double timeSeconds = 0.0;
    wpi::math::Pose3d pose;
  };

  struct FlipState {
    bool flipped = false;
    int64_t nextDrawFrame = 0;
  };

  struct Observation {
    detail::SimTag tag;
    wpi::math::Pose3d tagCamera;
    wpi::math::Pose3d tagRobot;
    wpi::math::Pose3d robotFieldMt1;
    wpi::math::Pose3d robotFieldMt2;
    std::array<std::array<double, 2>, 4> corners{};
    double tx = 0.0;
    double ty = 0.0;
    double txnc = 0.0;
    double tync = 0.0;
    double area = 0.0;
    double distance = 0.0;
    double ambiguity = 0.0;
    double sizePixels = 0.0;
    wpi::math::Translation3d poiTag;
    double poiDistance = 0.0;
    bool flipped = false;
    wpi::math::Pose3d tagCameraEstimate;
    wpi::math::Pose3d cameraTagEstimate;
    wpi::math::Pose3d tagRobotEstimate;
    wpi::math::Pose3d robotTagEstimate;
  };

  struct Frame {
    wpi::math::Pose3d robotPoseBlue;
    wpi::math::Pose3d cameraPoseRobot;
    int pipelineIndex = 0;
    std::string pipelineType;
    bool sendCorners = false;
    double captureLatencyMs = 0.0;
    double targetingLatencyMs = 0.0;
    bool priorityMissing = false;
    std::vector<Observation> observations;
    wpi::math::Pose3d mt1PoseBlue;
    wpi::math::Pose3d mt2PoseBlue;
    std::array<double, 6> mt1StdDevs{};
    std::array<double, 6> mt2StdDevs{};
    double avgDistance = 0.0;
    double avgArea = 0.0;
    double span = 0.0;

    std::vector<int> VisibleIds() const {
      std::vector<int> ids;
      ids.reserve(observations.size());
      for (const Observation& o : observations) {
        ids.push_back(o.tag.id);
      }
      return ids;
    }
  };

  Impl(std::string_view name, const LimelightHardware& hardware)
      : m_name(name.empty() ? "limelight" : name),
        m_telemetryPath("limelight_sim/" + m_name),
        m_hardware(hardware),
        m_cameraModel(hardware),
        m_random(std::random_device{}()),
        m_frameRateHz(hardware.GetFrameRate().value()) {
    wpi::nt::NetworkTableInstance instance =
        wpi::nt::NetworkTableInstance::GetDefault();
    std::shared_ptr<wpi::nt::NetworkTable> table = instance.GetTable(m_name);
    std::shared_ptr<wpi::nt::NetworkTable> sharedTable =
        instance.GetTable("limelightshared");
    wpi::nt::PubSubOptions sendAll;
    sendAll.sendAll = true;
    m_resultsPublisher =
        table->GetRawTopic("results_msgpack").Publish("msgpack", sendAll);
    m_protocolPublisher = table->GetIntegerTopic("protover").Publish();
    m_protocolPublisher.Set(Limelight::SUPPORTED_PROTOCOL_VERSION);
    m_payloadsPublisher = table->GetDoubleArrayTopic("payloads").Publish();
    m_codePipelineEnabledPublisher =
        table->GetIntegerTopic("getcodepipeline_enabled").Publish();
    m_txPublisher = table->GetDoubleTopic("tx").Publish();
    m_tyPublisher = table->GetDoubleTopic("ty").Publish();
    m_throttleSubscriber = table->GetDoubleTopic("throttle_set").Subscribe(0.0);
    m_pipelineSubscriber = table->GetDoubleTopic("pipeline").Subscribe(0.0);
    m_sharedMapSubscriber =
        sharedTable->GetStringTopic("map_set").Subscribe("");
    m_cameraPoseSubscriber =
        table->GetDoubleArrayTopic("camerapose_robotspace_set").Subscribe({});
    m_codePipelineEnableSubscriber =
        table->GetIntegerTopic("codepipeline_enable_set").Subscribe(0);
    m_codePipelineSubscriber =
        table->GetStringTopic("codepipeline_set").Subscribe("");
    m_ignoreSharedOrientationSubscriber =
        table->GetIntegerTopic("robot_orientation_ignoreshared_set")
            .Subscribe(0);
    m_robotOrientationSubscriber =
        table->GetDoubleArrayTopic("robot_orientation_set").Subscribe({});
    m_sharedRobotOrientationSubscriber =
        sharedTable->GetDoubleArrayTopic("robot_orientation_set").Subscribe({});
    m_fiducialIdFiltersSubscriber =
        table->GetDoubleArrayTopic("fiducial_id_filters_set").Subscribe({});
    m_fiducialOffsetSubscriber =
        table->GetDoubleArrayTopic("fiducial_offset_set").Subscribe({});
    m_priorityIdSubscriber =
        table->GetDoubleTopic("priorityid").Subscribe(-1.0);
    m_cropSubscriber = table->GetDoubleArrayTopic("crop").Subscribe({});
    m_keystoneSubscriber =
        table->GetDoubleArrayTopic("keystone_set").Subscribe({});
  }

  static bool IsFinitePose(const wpi::math::Pose3d& pose) {
    const auto& q = pose.Rotation().GetQuaternion();
    return std::isfinite(pose.X().value()) && std::isfinite(pose.Y().value()) &&
           std::isfinite(pose.Z().value()) && std::isfinite(q.W()) &&
           std::isfinite(q.X()) && std::isfinite(q.Y()) && std::isfinite(q.Z());
  }

  static int ClampInt(double value, int lo, int hi, int fallback) {
    return std::isfinite(value)
               ? static_cast<int>(std::clamp(value, static_cast<double>(lo),
                                             static_cast<double>(hi)))
               : fallback;
  }

  void Update(const wpi::math::Pose2d& robotPose) {
    Update(wpi::math::Pose3d{robotPose});
  }

  void Update(const wpi::math::Pose3d& robotPose) {
    if (!IsFinitePose(robotPose)) {
      return;
    }
    int64_t nowTicks = wpi::nt::Now();
    double nowSeconds = static_cast<double>(nowTicks) / NT_TICKS_PER_SECOND;
    if (nowSeconds < m_lastFrameSeconds) {
      m_lastFrameSeconds = -std::numeric_limits<double>::infinity();
      m_disconnectedUntilSeconds = -std::numeric_limits<double>::infinity();
      m_poseHistory.clear();
    }
    RecordPoseSample(nowSeconds, robotPose);
    int throttle = ClampInt(m_throttleSubscriber.Get(), 0, 1000, 0);
    double period =
        static_cast<double>(throttle + 1) / std::max(1.0, m_frameRateHz);
    if (nowSeconds - m_lastFrameSeconds < period) {
      return;
    }
    double dt = std::isfinite(m_lastFrameSeconds)
                    ? (nowSeconds - m_lastFrameSeconds)
                    : period;
    m_lastFrameSeconds = nowSeconds;
    if (!m_connected || nowSeconds < m_disconnectedUntilSeconds) {
      return;
    }
    if (m_disconnectsPerSecond > 0.0 &&
        NextDouble() < 1.0 - std::exp(-m_disconnectsPerSecond * dt)) {
      m_disconnectedUntilSeconds = nowSeconds + m_reconnectSeconds;
      return;
    }
    ++m_frameIndex;

    RefreshFieldMap();
    wpi::math::Pose3d cameraRobot = CurrentCameraPose();
    detail::SimPipeline pipeline = CurrentPipeline();
    int pipelineIndex = ClampInt(m_pipelineSubscriber.Get(), 0, 9, 0);

    Frame frame;
    frame.captureLatencyMs =
        Uniform(m_captureLatencyMinMs, m_captureLatencyMaxMs);
    frame.targetingLatencyMs =
        Uniform(m_targetingLatencyMinMs, m_targetingLatencyMaxMs);
    double captureSeconds =
        nowSeconds -
        (frame.captureLatencyMs + frame.targetingLatencyMs) / 1000.0;
    frame.robotPoseBlue = SamplePoseAt(captureSeconds, robotPose);
    frame.cameraPoseRobot = cameraRobot;
    frame.pipelineIndex = pipelineIndex;
    frame.pipelineType = pipeline.type;
    frame.sendCorners = pipeline.sendCorners;

    if (m_fieldMap && pipeline.IsAprilTag()) {
      Observe(frame, pipeline);
    }
    m_visibleTagIds = frame.VisibleIds();

    UpdateVisualizationState(frame);
    std::vector<uint8_t> envelope = Encode(frame, nowSeconds);
    m_resultsPublisher.Set(envelope, nowTicks);
    std::array<double, 2> payloads{0.0, static_cast<double>(envelope.size())};
    m_payloadsPublisher.Set(payloads);
    m_codePipelineEnabledPublisher.Set(m_overrideActive ? 1 : 0);
    PublishBasicTargeting(frame);
  }

  void RecordPoseSample(double timeSeconds, const wpi::math::Pose3d& pose) {
    if (!m_poseHistory.empty() &&
        timeSeconds < m_poseHistory.back().timeSeconds) {
      m_poseHistory.clear();
    }
    m_poseHistory.push_back(PoseSample{timeSeconds, pose});
    double cutoff = timeSeconds - kPoseHistoryWindowSeconds;
    while (
        m_poseHistory.size() > kMaxPoseHistory ||
        (m_poseHistory.size() > 2 && m_poseHistory[1].timeSeconds < cutoff)) {
      m_poseHistory.erase(m_poseHistory.begin());
    }
  }

  static wpi::math::Pose3d InterpolatePose(const wpi::math::Pose3d& before,
                                           const wpi::math::Pose3d& after,
                                           double t) {
    wpi::math::Translation3d trans{before.X() + (after.X() - before.X()) * t,
                                   before.Y() + (after.Y() - before.Y()) * t,
                                   before.Z() + (after.Z() - before.Z()) * t};
    wpi::math::Rotation3d rot =
        before.Rotation().Interpolate(after.Rotation(), t);
    return wpi::math::Pose3d{trans, rot};
  }

  wpi::math::Pose3d SamplePoseAt(double targetSeconds,
                                 const wpi::math::Pose3d& fallback) const {
    if (m_poseHistory.empty()) {
      return fallback;
    }
    if (targetSeconds <= m_poseHistory.front().timeSeconds) {
      return m_poseHistory.front().pose;
    }
    if (targetSeconds >= m_poseHistory.back().timeSeconds) {
      return m_poseHistory.back().pose;
    }
    for (size_t i = m_poseHistory.size() - 1; i > 0; --i) {
      const PoseSample& after = m_poseHistory[i];
      const PoseSample& before = m_poseHistory[i - 1];
      if (targetSeconds >= before.timeSeconds) {
        double span = after.timeSeconds - before.timeSeconds;
        if (span <= 1e-12) {
          return after.pose;
        }
        return InterpolatePose(before.pose, after.pose,
                               (targetSeconds - before.timeSeconds) / span);
      }
    }
    return fallback;
  }

  void RefreshFieldMap() {
    int64_t change = m_sharedMapSubscriber.GetLastChange();
    if (change == m_lastSharedMapChange &&
        (m_fieldMap || m_warnedNoMap || m_sharedMapState == "parseError")) {
      return;
    }
    m_lastSharedMapChange = change;
    std::string shared = m_sharedMapSubscriber.Get();
    if (!shared.empty()) {
      if (shared != m_lastSharedMapRaw) {
        m_lastSharedMapRaw = shared;
        std::shared_ptr<const detail::SimFieldMap> parsed =
            ParseFieldMap(shared, "shared map");
        if (parsed) {
          m_fieldMap = parsed;
          m_sharedMapActive = true;
          m_sharedMapState = "active";
        } else {
          m_fieldMap = m_explicitFieldMap;
          m_sharedMapActive = false;
          m_sharedMapState = "parseError";
        }
      }
      return;
    }
    if (!m_lastSharedMapRaw.empty()) {
      m_lastSharedMapRaw.clear();
      m_sharedMapActive = false;
      m_sharedMapState = "off";
      m_fieldMap = m_explicitFieldMap;
    }
    if (!m_fieldMap && !m_warnedNoMap) {
      m_warnedNoMap = true;
      WPILIB_ReportWarning(
          "LimelightSim - {}: no field map. Publish one with "
          "Limelight::SetSharedMap or call WithFieldMap. The sim will see no "
          "tags until then.",
          m_name);
    }
  }

  std::shared_ptr<const detail::SimFieldMap> ParseFieldMap(
      std::string_view contents, std::string_view source) const {
    try {
      return std::make_shared<detail::SimFieldMap>(
          detail::SimFieldMap::Parse(contents));
    } catch (const std::exception& ex) {
      WPILIB_ReportWarning("LimelightSim - {}: could not parse the {}: {}",
                           m_name, source, ex.what());
      return nullptr;
    }
  }

  wpi::math::Pose3d CurrentCameraPose() {
    std::vector<double> published = m_cameraPoseSubscriber.Get();
    if (published.size() >= 6 &&
        std::ranges::all_of(published,
                            [](double v) { return std::isfinite(v); }) &&
        !IsZero(published)) {
      return wpi::math::Pose3d{
          wpi::math::Translation3d{wpi::units::meter_t{published[0]},
                                   wpi::units::meter_t{published[1]},
                                   wpi::units::meter_t{published[2]}},
          wpi::math::Rotation3d{wpi::units::degree_t{published[3]},
                                wpi::units::degree_t{published[4]},
                                wpi::units::degree_t{published[5]}}};
    }
    if (m_cameraPoseRobotSpace.has_value()) {
      return *m_cameraPoseRobotSpace;
    }
    if (!m_warnedNoCameraPose) {
      m_warnedNoCameraPose = true;
      WPILIB_ReportWarning(
          "LimelightSim - {}: no camera pose. Pass one to the Limelight "
          "constructor or call WithCameraPose. Using the robot center.",
          m_name);
    }
    return wpi::math::Pose3d{};
  }

  detail::SimPipeline CurrentPipeline() {
    bool enabled = m_codePipelineEnableSubscriber.Get() != 0;
    if (enabled) {
      std::string overrideRaw = m_codePipelineSubscriber.Get();
      if (overrideRaw.empty()) {
        m_overrideActive = false;
        m_overrideState = "noString";
      } else {
        if (overrideRaw != m_lastOverrideRaw) {
          m_lastOverrideRaw = overrideRaw;
          detail::SimPipeline parsed;
          if (detail::SimPipeline::TryParse(overrideRaw, parsed)) {
            m_cachedOverridePipeline = std::move(parsed);
            m_overrideParseError = false;
          } else {
            m_cachedOverridePipeline.reset();
            m_overrideParseError = true;
          }
        }
        if (m_overrideParseError) {
          m_overrideActive = false;
          m_overrideState = "parseError";
        } else {
          m_overrideActive = true;
          m_overrideState = "active";
          return *m_cachedOverridePipeline;
        }
      }
    } else {
      m_overrideActive = false;
      m_overrideState = "off";
    }
    int index = ClampInt(m_pipelineSubscriber.Get(), 0, 9, 0);
    auto it = m_pipelines.find(index);
    return it != m_pipelines.end() ? it->second
                                   : detail::SimPipeline::DefaultAprilTag();
  }

  std::vector<double> PublishedRobotOrientation() const {
    bool ignoreShared = m_ignoreSharedOrientationSubscriber.Get() != 0;
    std::vector<double> own = m_robotOrientationSubscriber.Get();
    if (ignoreShared) {
      return own;
    }
    std::vector<double> shared = m_sharedRobotOrientationSubscriber.Get();
    return !shared.empty() ? shared : own;
  }

  void Observe(Frame& frame, const detail::SimPipeline& pipeline) {
    wpi::math::Pose3d robotCenter = BlueToCenter(frame.robotPoseBlue);
    wpi::math::Transform3d robotToCamera{frame.cameraPoseRobot.Translation(),
                                         frame.cameraPoseRobot.Rotation()};
    wpi::math::Pose3d cameraCenter = robotCenter.TransformBy(robotToCamera);
    std::vector<double> idFilterOverride = m_fiducialIdFiltersSubscriber.Get();
    std::vector<double> poiOverride = m_fiducialOffsetSubscriber.Get();
    std::array<std::array<double, 2>, 4> cropQuad = CropQuad(pipeline);

    for (const detail::SimTag& tag : m_fieldMap->tags) {
      bool allowed = !idFilterOverride.empty()
                         ? AllowedByOverride(idFilterOverride, tag.id)
                         : pipeline.AllowsId(tag.id);
      if (!allowed) {
        continue;
      }
      wpi::math::Pose3d tagCamera =
          tag.poseFieldCenter.RelativeTo(cameraCenter);
      double distance = tagCamera.Translation().Norm().value();
      if (tagCamera.X().value() <= 0.05 || distance > m_maxRangeMeters) {
        continue;
      }
      wpi::math::Translation3d normal =
          wpi::math::Translation3d{wpi::units::meter_t{1.0},
                                   wpi::units::meter_t{0.0},
                                   wpi::units::meter_t{0.0}}
              .RotateBy(tag.poseFieldCenter.Rotation());
      wpi::math::Translation3d toCamera =
          cameraCenter.Translation() - tag.poseFieldCenter.Translation();
      double cosine = (normal.X().value() * toCamera.X().value() +
                       normal.Y().value() * toCamera.Y().value() +
                       normal.Z().value() * toCamera.Z().value()) /
                      toCamera.Norm().value();
      double viewAngle = std::acos(std::clamp(cosine, -1.0, 1.0)) * kRadToDeg;
      if (cosine <= 0.0 || viewAngle > m_maxViewAngleDegrees) {
        continue;
      }
      double half = tag.sizeMeters > 0.0 ? tag.sizeMeters / 2.0
                                         : (pipeline.tagSizeMeters > 0.0
                                                ? pipeline.tagSizeMeters / 2.0
                                                : kTagHalfSizeFallback);
      std::array<wpi::math::Translation3d, 4> worldCorners =
          detail::SimFieldMap::TagCorners(tag, half);
      std::array<std::array<double, 2>, 4> corners{};
      bool visible = true;
      for (size_t i = 0; i < 4 && visible; ++i) {
        wpi::math::Pose3d cornerField{worldCorners[i], wpi::math::Rotation3d{}};
        std::optional<std::array<double, 2>> pixel = m_cameraModel.Project(
            cornerField.RelativeTo(cameraCenter).Translation());
        visible = pixel.has_value() && m_cameraModel.Inside(*pixel) &&
                  InsideQuad(*pixel, cropQuad);
        if (visible) {
          corners[i] = *pixel;
        }
      }
      if (!visible) {
        continue;
      }
      Observation o;
      o.tag = tag;
      o.tagCamera = tagCamera;
      o.tagRobot = tag.poseFieldCenter.RelativeTo(robotCenter);
      o.corners = corners;
      o.distance = distance;
      o.poiTag = PointOfInterest(pipeline, tag, poiOverride);
      wpi::math::Translation3d poiCamera =
          tagCamera.Translation() + o.poiTag.RotateBy(tagCamera.Rotation());
      o.poiDistance = poiCamera.Norm().value();
      o.txnc = m_cameraModel.TxDegrees(poiCamera) +
               Gaussian(kAngleNoisePerPixel * m_pixelNoiseSigma);
      o.tync = m_cameraModel.TyDegrees(poiCamera) +
               Gaussian(kAngleNoisePerPixel * m_pixelNoiseSigma);
      o.area = m_cameraModel.AreaPercent(corners);
      std::array<double, 2> crossDegrees =
          CrosshairOffsetDegrees(pipeline, o.area / 100.0);
      o.tx = o.txnc - crossDegrees[0];
      o.ty = o.tync - crossDegrees[1];
      o.sizePixels = MeanSidePixels(corners);
      frame.observations.push_back(std::move(o));
    }
    if (frame.observations.empty()) {
      return;
    }
    SortTargets(frame, pipeline.sortMode);
    EstimatePoses(frame, robotCenter, robotToCamera);
  }

  void SortTargets(Frame& frame, int sortMode) const {
    auto& targets = frame.observations;
    std::stable_sort(targets.begin(), targets.end(),
                     [sortMode](const Observation& a, const Observation& b) {
                       switch (sortMode) {
                         case 1:
                           return a.area < b.area;
                         case 2:
                           return -a.ty < -b.ty;
                         case 3:
                           return a.ty < b.ty;
                         case 4:
                           return -a.tx < -b.tx;
                         case 5:
                           return a.tx < b.tx;
                         case 6:
                           return std::hypot(a.tx, a.ty) <
                                  std::hypot(b.tx, b.ty);
                         default:
                           return -a.area < -b.area;
                       }
                     });
    int priorityId = ClampInt(m_priorityIdSubscriber.Get(), -1,
                              std::numeric_limits<int>::max(), -1);
    if (priorityId >= 0) {
      bool found = false;
      for (size_t i = 0; i < targets.size(); ++i) {
        if (targets[i].tag.id == priorityId) {
          Observation priority = std::move(targets[i]);
          targets.erase(targets.begin() + static_cast<std::ptrdiff_t>(i));
          targets.insert(targets.begin(), std::move(priority));
          found = true;
          break;
        }
      }
      frame.priorityMissing = !found;
    }
  }

  std::array<std::array<double, 2>, 4> CropQuad(
      const detail::SimPipeline& pipeline) const {
    double xMin = ClampUnit(std::min(pipeline.cropXMin, pipeline.cropXMax));
    double xMax = ClampUnit(std::max(pipeline.cropXMin, pipeline.cropXMax));
    double yMin = ClampUnit(std::min(pipeline.cropYMin, pipeline.cropYMax));
    double yMax = ClampUnit(std::max(pipeline.cropYMin, pipeline.cropYMax));
    std::vector<double> crop = m_cropSubscriber.Get();
    bool clearedCrop = crop.size() >= 4 && crop[0] == -1.0 && crop[1] == 1.0 &&
                       crop[2] == -1.0 && crop[3] == 1.0;
    if (crop.size() >= 4 &&
        std::ranges::all_of(crop, [](double v) { return std::isfinite(v); }) &&
        !IsZero(crop) && !clearedCrop) {
      xMin = ClampUnit(std::min(crop[0], crop[1]));
      xMax = ClampUnit(std::max(crop[0], crop[1]));
      yMin = ClampUnit(std::min(crop[2], crop[3]));
      yMax = ClampUnit(std::max(crop[2], crop[3]));
    }
    double perspectiveH = pipeline.perspectiveH;
    double perspectiveV = pipeline.perspectiveV;
    if (perspectiveH == 0.0 && perspectiveV == 0.0) {
      std::vector<double> keystone = m_keystoneSubscriber.Get();
      if (keystone.size() == 2 &&
          std::ranges::all_of(keystone,
                              [](double v) { return std::isfinite(v); }) &&
          !IsZero(keystone)) {
        perspectiveH = keystone[0];
        perspectiveV = keystone[1];
      }
    }
    perspectiveH = std::clamp(perspectiveH, -0.95, 0.95);
    perspectiveV = std::clamp(perspectiveV, -0.95, 0.95);

    double left = (xMin + 1.0) / 2.0 * m_cameraModel.width;
    double right = (xMax + 1.0) / 2.0 * m_cameraModel.width;
    double top = (1.0 - (yMax + 1.0) / 2.0) * m_cameraModel.height;
    double bottom = (1.0 - (yMin + 1.0) / 2.0) * m_cameraModel.height;
    double w = right - left;
    double h = bottom - top;
    std::array<std::array<double, 2>, 4> quad{
        {{left, top}, {right, top}, {right, bottom}, {left, bottom}}};
    if (perspectiveH > 0.001) {
      quad[1][1] += perspectiveH * h * 0.5;
      quad[2][1] -= perspectiveH * h * 0.5;
    } else if (perspectiveH < -0.001) {
      quad[0][1] += -perspectiveH * h * 0.5;
      quad[3][1] -= -perspectiveH * h * 0.5;
    }
    if (perspectiveV > 0.001) {
      quad[3][0] += perspectiveV * w * 0.5;
      quad[2][0] -= perspectiveV * w * 0.5;
    } else if (perspectiveV < -0.001) {
      quad[0][0] += -perspectiveV * w * 0.5;
      quad[1][0] -= -perspectiveV * w * 0.5;
    }
    return quad;
  }

  static double ClampUnit(double value) { return std::clamp(value, -1.0, 1.0); }

  static bool InsideQuad(const std::array<double, 2>& p,
                         const std::array<std::array<double, 2>, 4>& quad) {
    for (size_t i = 0; i < 4; ++i) {
      const auto& a = quad[i];
      const auto& b = quad[(i + 1) % 4];
      double cross =
          (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0]);
      if (cross < 0.0) {
        return false;
      }
    }
    return true;
  }

  std::array<double, 2> CrosshairOffsetDegrees(
      const detail::SimPipeline& pipeline, double normalizedArea) const {
    std::array<double, 2> cross = pipeline.Crosshair(normalizedArea);
    if (cross[0] == 0.0 && cross[1] == 0.0) {
      return {0.0, 0.0};
    }
    std::array<double, 2> crossPixel =
        m_cameraModel.NormalizedToPixel(cross[0], cross[1]);
    std::array<double, 2> centerPixel =
        m_cameraModel.NormalizedToPixel(0.0, 0.0);
    std::array<double, 2> atCross =
        m_cameraModel.PixelToDegrees(crossPixel[0], crossPixel[1]);
    std::array<double, 2> atCenter =
        m_cameraModel.PixelToDegrees(centerPixel[0], centerPixel[1]);
    return {atCross[0] - atCenter[0], atCross[1] - atCenter[1]};
  }

  static wpi::math::Translation3d PointOfInterest(
      const detail::SimPipeline& pipeline, const detail::SimTag& tag,
      std::span<const double> overridePoi) {
    if (!IsZero(pipeline.poi)) {
      return wpi::math::Translation3d{wpi::units::meter_t{pipeline.poi[0]},
                                      wpi::units::meter_t{pipeline.poi[1]},
                                      wpi::units::meter_t{pipeline.poi[2]}};
    }
    if (overridePoi.size() == 3 &&
        std::ranges::all_of(overridePoi,
                            [](double v) { return std::isfinite(v); }) &&
        !IsZero(overridePoi)) {
      return wpi::math::Translation3d{wpi::units::meter_t{overridePoi[0]},
                                      wpi::units::meter_t{overridePoi[1]},
                                      wpi::units::meter_t{overridePoi[2]}};
    }
    if (pipeline.useMapPoi && tag.poi.size() == 3) {
      return wpi::math::Translation3d{wpi::units::meter_t{tag.poi[0]},
                                      wpi::units::meter_t{tag.poi[1]},
                                      wpi::units::meter_t{tag.poi[2]}};
    }
    return wpi::math::Translation3d{};
  }

  static bool IsZero(std::span<const double> values) {
    return std::ranges::all_of(values, [](double v) { return v == 0.0; });
  }

  void EstimatePoses(Frame& frame, const wpi::math::Pose3d& robotCenter,
                     const wpi::math::Transform3d& robotToCamera) {
    size_t count = frame.observations.size();
    double sumDistance = 0.0;
    double sumArea = 0.0;
    for (const Observation& o : frame.observations) {
      sumDistance += o.distance;
      sumArea += o.area;
    }
    frame.avgDistance = sumDistance / static_cast<double>(count);
    frame.avgArea = sumArea / static_cast<double>(count);
    frame.span = 0.0;
    for (const Observation& a : frame.observations) {
      for (const Observation& b : frame.observations) {
        frame.span = std::max(frame.span,
                              a.tag.poseFieldCenter.Translation()
                                  .Distance(b.tag.poseFieldCenter.Translation())
                                  .value());
      }
    }

    double focal = m_cameraModel.FocalLengthPixels();
    double sumXy = 0.0;
    double sumYaw = 0.0;
    for (Observation& o : frame.observations) {
      double angular = m_pixelNoiseSigma / focal;
      double lateral = o.distance * angular;
      double range = kRangeGain * o.distance * m_pixelNoiseSigma /
                     std::max(1.0, o.sizePixels);
      double yaw = 2.0 * m_pixelNoiseSigma / std::max(1.0, o.sizePixels);
      sumXy += std::hypot(lateral, range) / std::numbers::sqrt2;
      sumYaw += yaw;
      o.ambiguity = AmbiguityOf(o);
      o.flipped = GetFlipState(o);
      wpi::math::Pose3d base = o.flipped ? MirroredTagCamera(o) : o.tagCamera;
      double roll = m_pixelNoiseSigma / std::max(1.0, o.sizePixels);
      o.tagCameraEstimate = wpi::math::Pose3d{
          base.Translation() +
              wpi::math::Translation3d{wpi::units::meter_t{Gaussian(range)},
                                       wpi::units::meter_t{Gaussian(lateral)},
                                       wpi::units::meter_t{Gaussian(lateral)}},
          base.Rotation().RotateBy(
              wpi::math::Rotation3d{wpi::units::radian_t{Gaussian(roll)},
                                    wpi::units::radian_t{Gaussian(yaw)},
                                    wpi::units::radian_t{Gaussian(yaw)}})};
      o.cameraTagEstimate = wpi::math::Pose3d{}.RelativeTo(o.tagCameraEstimate);
      o.tagRobotEstimate = wpi::math::Pose3d{robotToCamera.Translation(),
                                             robotToCamera.Rotation()}
                               .TransformBy(wpi::math::Transform3d{
                                   o.tagCameraEstimate.Translation(),
                                   o.tagCameraEstimate.Rotation()});
      o.robotTagEstimate = wpi::math::Pose3d{}.RelativeTo(o.tagRobotEstimate);
      o.robotFieldMt1 =
          o.tag.poseFieldCenter.TransformBy(wpi::math::Transform3d{
              o.tagRobotEstimate.Translation(), o.tagRobotEstimate.Rotation()}
                                                .Inverse());
    }

    double countD = static_cast<double>(count);
    double rootCount = std::sqrt(countD);
    double mt1Xy = sumXy / countD / rootCount;
    double mt1Yaw = (sumYaw / countD / rootCount) * kRadToDeg;
    double mt2Xy = mt1Xy * kMt2NoiseFactor;
    frame.mt1StdDevs = {mt1Xy,        mt1Xy,        mt1Xy / 2.0,
                        mt1Yaw / 2.0, mt1Yaw / 2.0, mt1Yaw};
    frame.mt2StdDevs = {mt2Xy, mt2Xy, mt2Xy / 2.0, 0.1, 0.1, 0.1};

    wpi::math::Pose3d mt1Center = count == 1
                                      ? frame.observations[0].robotFieldMt1
                                      : Noisy(robotCenter, mt1Xy, mt1Yaw);

    std::vector<double> orient = PublishedRobotOrientation();
    double publishedYaw =
        (orient.size() > 0 && std::isfinite(orient[0])) ? orient[0] : 0.0;
    double publishedPitch =
        (orient.size() > 2 && std::isfinite(orient[2])) ? orient[2] : 0.0;
    double publishedRoll =
        (orient.size() > 4 && std::isfinite(orient[4])) ? orient[4] : 0.0;
    wpi::math::Rotation3d publishedRotation{
        wpi::units::degree_t{publishedRoll},
        wpi::units::degree_t{publishedPitch},
        wpi::units::degree_t{publishedYaw}};
    wpi::math::Translation3d mt2Sum;
    for (Observation& o : frame.observations) {
      wpi::math::Translation3d tagFromRobot =
          o.tagRobot.Translation().RotateBy(publishedRotation);
      wpi::math::Translation3d tagRobotPos =
          o.tag.poseFieldCenter.Translation() - tagFromRobot;
      o.robotFieldMt2 = wpi::math::Pose3d{
          wpi::math::Translation3d{tagRobotPos.X(), tagRobotPos.Y(),
                                   robotCenter.Z()},
          publishedRotation};
      mt2Sum = mt2Sum + tagRobotPos;
    }
    wpi::math::Translation3d mt2Position{
        wpi::units::meter_t{mt2Sum.X().value() / countD},
        wpi::units::meter_t{mt2Sum.Y().value() / countD}, robotCenter.Z()};
    wpi::math::Pose3d mt2Center{
        Noisy(wpi::math::Pose3d{mt2Position, publishedRotation}, mt2Xy, 0.0)
            .Translation(),
        publishedRotation};
    frame.mt1PoseBlue = CenterToBlue(mt1Center);
    frame.mt2PoseBlue = CenterToBlue(mt2Center);
  }

  bool GetFlipState(const Observation& o) {
    auto it = m_flipStates.find(o.tag.id);
    if (it == m_flipStates.end() || m_frameIndex >= it->second.nextDrawFrame) {
      bool flipped = NextDouble() < FlipProbability(o.ambiguity);
      std::uniform_int_distribution<int> holdDist{kFlipHoldMinFrames,
                                                  kFlipHoldMaxFrames};
      int64_t hold = holdDist(m_random);
      it = m_flipStates
               .insert_or_assign(o.tag.id,
                                 FlipState{flipped, m_frameIndex + hold})
               .first;
    }
    return it->second.flipped;
  }

  double AmbiguityOf(const Observation& o) const {
    if (m_pixelNoiseSigma <= 0.0) {
      return 0.0;
    }
    double cue = EdgeAsymmetryPixels(o.corners);
    return std::min(1.0,
                    kAmbiguityGain * m_pixelNoiseSigma / std::max(cue, 1e-6));
  }

  static double EdgeAsymmetryPixels(
      const std::array<std::array<double, 2>, 4>& c) {
    double top = std::hypot(c[3][0] - c[2][0], c[3][1] - c[2][1]);
    double bottom = std::hypot(c[0][0] - c[1][0], c[0][1] - c[1][1]);
    double left = std::hypot(c[0][0] - c[3][0], c[0][1] - c[3][1]);
    double right = std::hypot(c[1][0] - c[2][0], c[1][1] - c[2][1]);
    return std::abs(top - bottom) + std::abs(left - right);
  }

  static double FlipProbability(double ambiguity) {
    if (ambiguity <= kFlipThreshold) {
      return 0.0;
    }
    return 0.5 * (ambiguity - kFlipThreshold) / (1.0 - kFlipThreshold);
  }

  static double MeanSidePixels(
      const std::array<std::array<double, 2>, 4>& corners) {
    double sum = 0.0;
    for (size_t i = 0; i < 4; ++i) {
      const auto& a = corners[i];
      const auto& b = corners[(i + 1) % 4];
      sum += std::hypot(a[0] - b[0], a[1] - b[1]);
    }
    return sum / 4.0;
  }

  wpi::math::Pose3d Noisy(const wpi::math::Pose3d& pose, double xySigma,
                          double yawSigmaDegrees) {
    return wpi::math::Pose3d{
        pose.Translation() +
            wpi::math::Translation3d{
                wpi::units::meter_t{Gaussian(xySigma)},
                wpi::units::meter_t{Gaussian(xySigma)},
                wpi::units::meter_t{Gaussian(xySigma / 2.0)}},
        pose.Rotation().RotateBy(wpi::math::Rotation3d{
            wpi::units::radian_t{0.0}, wpi::units::radian_t{0.0},
            wpi::units::radian_t{Gaussian(yawSigmaDegrees) * kDegToRad}})};
  }

  static wpi::math::Pose3d MirroredTagCamera(const Observation& o) {
    wpi::math::Translation3d t = o.tagCamera.Translation();
    wpi::math::Translation3d x = t * (-1.0 / t.Norm().value());
    wpi::math::Translation3d up =
        wpi::math::Translation3d{wpi::units::meter_t{0.0},
                                 wpi::units::meter_t{0.0},
                                 wpi::units::meter_t{1.0}}
            .RotateBy(o.tagCamera.Rotation());
    double along = up.X().value() * x.X().value() +
                   up.Y().value() * x.Y().value() +
                   up.Z().value() * x.Z().value();
    wpi::math::Translation3d z = up - x * along;
    if (z.Norm().value() < 1e-6) {
      z = wpi::math::Translation3d{wpi::units::meter_t{0.0},
                                   wpi::units::meter_t{0.0},
                                   wpi::units::meter_t{1.0}} -
          x * x.Z().value();
    }
    z = z * (1.0 / z.Norm().value());
    wpi::math::Translation3d y{
        wpi::units::meter_t{z.Y().value() * x.Z().value() -
                            z.Z().value() * x.Y().value()},
        wpi::units::meter_t{z.Z().value() * x.X().value() -
                            z.X().value() * x.Z().value()},
        wpi::units::meter_t{z.X().value() * x.Y().value() -
                            z.Y().value() * x.X().value()}};
    Eigen::Matrix3d frame;
    frame(0, 0) = x.X().value();
    frame(1, 0) = x.Y().value();
    frame(2, 0) = x.Z().value();
    frame(0, 1) = y.X().value();
    frame(1, 1) = y.Y().value();
    frame(2, 1) = y.Z().value();
    frame(0, 2) = z.X().value();
    frame(1, 2) = z.Y().value();
    frame(2, 2) = z.Z().value();
    wpi::math::Rotation3d headOn{frame};
    wpi::math::Rotation3d lean =
        headOn.Inverse().RotateBy(o.tagCamera.Rotation());
    return wpi::math::Pose3d{t, headOn.RotateBy(lean.Inverse())};
  }

  wpi::math::Pose3d BlueToCenter(const wpi::math::Pose3d& blue) const {
    if (!m_fieldMap) {
      return blue;
    }
    return wpi::math::Pose3d{
        blue.Translation() -
            wpi::math::Translation3d{
                wpi::units::meter_t{m_fieldMap->fieldLengthMeters / 2.0},
                wpi::units::meter_t{m_fieldMap->fieldWidthMeters / 2.0},
                wpi::units::meter_t{0.0}},
        blue.Rotation()};
  }

  wpi::math::Pose3d CenterToBlue(const wpi::math::Pose3d& center) const {
    if (!m_fieldMap) {
      return center;
    }
    return wpi::math::Pose3d{
        center.Translation() +
            wpi::math::Translation3d{
                wpi::units::meter_t{m_fieldMap->fieldLengthMeters / 2.0},
                wpi::units::meter_t{m_fieldMap->fieldWidthMeters / 2.0},
                wpi::units::meter_t{0.0}},
        center.Rotation()};
  }

  wpi::math::Pose3d BlueToRed(const wpi::math::Pose3d& blue) const {
    if (!m_fieldMap) {
      return blue;
    }
    return wpi::math::Pose3d{
        wpi::math::Translation3d{
            wpi::units::meter_t{m_fieldMap->fieldLengthMeters -
                                blue.X().value()},
            wpi::units::meter_t{m_fieldMap->fieldWidthMeters -
                                blue.Y().value()},
            blue.Z()},
        blue.Rotation().RotateBy(wpi::math::Rotation3d{
            wpi::units::radian_t{0.0}, wpi::units::radian_t{0.0},
            wpi::units::radian_t{std::numbers::pi}})};
  }

  static bool AllowedByOverride(std::span<const double> filter, int id) {
    if (filter.empty()) {
      return true;
    }
    for (double v : filter) {
      if (std::isfinite(v) && detail::SafeInt(v, -1) == id) {
        return true;
      }
    }
    return false;
  }

  double NextDouble() {
    std::uniform_real_distribution<double> dist{0.0, 1.0};
    return dist(m_random);
  }

  double Uniform(double minVal, double maxVal) {
    return minVal + NextDouble() * (maxVal - minVal);
  }

  double Gaussian(double sigma) {
    if (sigma <= 0.0) {
      return 0.0;
    }
    std::normal_distribution<double> dist{0.0, sigma};
    return dist(m_random);
  }

  static const Observation* PrimaryTarget(const Frame& frame) {
    return (frame.observations.empty() || frame.priorityMissing)
               ? nullptr
               : &frame.observations[0];
  }

  static std::array<double, 6> PoseArray(const wpi::math::Pose3d* pose) {
    if (pose == nullptr) {
      return {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    }
    return {pose->X().value(),
            pose->Y().value(),
            pose->Z().value(),
            pose->Rotation().X().value() * kRadToDeg,
            pose->Rotation().Y().value() * kRadToDeg,
            pose->Rotation().Z().value() * kRadToDeg};
  }

  void PublishBasicTargeting(const Frame& frame) {
    const Observation* primary = PrimaryTarget(frame);
    m_txPublisher.Set(primary == nullptr ? 0.0 : primary->tx);
    m_tyPublisher.Set(primary == nullptr ? 0.0 : primary->ty);
  }

  std::vector<uint8_t> Encode(const Frame& frame, double nowSeconds) const {
    bool valid = !frame.observations.empty();
    const Observation* primary = PrimaryTarget(frame);
    detail::MsgPackWriter w;
    static constexpr std::array<double, 6> kZero6{};
    w.StartMap(39);
    w.Entry("v", valid);
    w.Entry("ts", nowSeconds * 1000.0);
    w.Entry("ts_us", static_cast<int64_t>(nowSeconds * 1e6));
    int64_t sysMicros = std::chrono::duration_cast<std::chrono::microseconds>(
                            std::chrono::system_clock::now().time_since_epoch())
                            .count();
    w.Entry("ts_sys", sysMicros);
    w.Entry("fidx", m_frameIndex);
    w.Entry("tl", frame.targetingLatencyMs);
    w.Entry("cl", frame.captureLatencyMs);
    w.Entry("pID", static_cast<int64_t>(frame.pipelineIndex));
    w.Entry("pTYPE", frame.pipelineType);
    w.Entry("stdev_mt1", valid ? std::span<const double>{frame.mt1StdDevs}
                               : std::span<const double>{kZero6});
    w.Entry("stdev_mt2", valid ? std::span<const double>{frame.mt2StdDevs}
                               : std::span<const double>{kZero6});
    wpi::math::Pose3d centerMt1;
    wpi::math::Pose3d centerMt2;
    wpi::math::Pose3d redMt1;
    wpi::math::Pose3d redMt2;
    if (valid) {
      centerMt1 = BlueToCenter(frame.mt1PoseBlue);
      centerMt2 = BlueToCenter(frame.mt2PoseBlue);
      redMt1 = BlueToRed(frame.mt1PoseBlue);
      redMt2 = BlueToRed(frame.mt2PoseBlue);
    }
    w.Entry("botpose", PoseArray(valid ? &centerMt1 : nullptr));
    w.Entry("botpose_wpiblue", PoseArray(valid ? &frame.mt1PoseBlue : nullptr));
    w.Entry("botpose_wpired", PoseArray(valid ? &redMt1 : nullptr));
    w.Entry("botpose_orb", PoseArray(valid ? &centerMt2 : nullptr));
    w.Entry("botpose_orb_wpiblue",
            PoseArray(valid ? &frame.mt2PoseBlue : nullptr));
    w.Entry("botpose_orb_wpired", PoseArray(valid ? &redMt2 : nullptr));
    w.Entry("botpose_tagcount",
            static_cast<int64_t>(frame.observations.size()));
    w.Entry("botpose_span", frame.span);
    w.Entry("botpose_avgdist", frame.avgDistance);
    w.Entry("botpose_avgarea", frame.avgArea);
    w.Entry("t6c_rs", PoseArray(&frame.cameraPoseRobot));
    w.Entry("tx", primary == nullptr ? 0.0 : primary->tx);
    w.Entry("ty", primary == nullptr ? 0.0 : primary->ty);
    w.Entry("txnc", primary == nullptr ? 0.0 : primary->txnc);
    w.Entry("tync", primary == nullptr ? 0.0 : primary->tync);
    w.Entry("ta", primary == nullptr ? 0.0 : primary->area);
    w.Entry("tdist", primary == nullptr ? 0.0 : primary->poiDistance);
    w.String("Fiducial");
    w.StartArray(frame.observations.size());
    for (const Observation& o : frame.observations) {
      w.StartMap(16);
      w.Entry("fID", static_cast<int64_t>(o.tag.id));
      w.Entry("fam", o.tag.family);
      w.Entry("fielded", true);
      w.Entry("ambig", o.ambiguity);
      w.Entry("tx", o.tx);
      w.Entry("ty", o.ty);
      w.Entry("tx_nocross", o.txnc);
      w.Entry("ty_nocross", o.tync);
      w.Entry("ta", o.area);
      w.String("pts");
      if (frame.sendCorners) {
        w.StartArray(4);
        for (const auto& corner : o.corners) {
          w.Doubles(corner);
        }
        w.FinishArray();
      } else {
        w.StartArray(0);
        w.FinishArray();
      }
      w.Entry("t6c_ts", PoseArray(&o.cameraTagEstimate));
      w.Entry("t6t_cs", PoseArray(&o.tagCameraEstimate));
      w.Entry("t6t_rs", PoseArray(&o.tagRobotEstimate));
      w.Entry("t6r_ts", PoseArray(&o.robotTagEstimate));
      w.Entry("t6r_fs", PoseArray(&o.robotFieldMt1));
      w.Entry("t6r_fs_orb", PoseArray(&o.robotFieldMt2));
      w.FinishMap();
    }
    w.FinishArray();
    w.String("imu");
    WriteImu(w, frame);
    w.String("hw");
    w.StartMap(7);
    w.Entry("temp", 45.0);
    w.Entry("cpu", 30.0);
    w.Entry("ram", 40.0);
    w.Entry("fps", m_frameRateHz);
    w.Entry("dfree", static_cast<int64_t>(1000));
    w.Entry("dtot", static_cast<int64_t>(4000));
    w.Entry("cid", "sim");
    w.FinishMap();
    w.String("intrinsics");
    w.StartMap(7);
    w.Entry("customcal", false);
    w.Entry("hfov", m_cameraModel.HfovDegrees());
    w.Entry("vfov", m_cameraModel.VfovDegrees());
    w.Entry("resw", static_cast<double>(m_hardware.GetWidthPixels()));
    w.Entry("resh", static_cast<double>(m_hardware.GetHeightPixels()));
    w.Entry("cameramatrix", m_hardware.GetCameraMatrix());
    w.Entry("distcoeffs", m_hardware.GetDistortion());
    w.FinishMap();
    w.Entry("hwtype", static_cast<int64_t>(m_hardware.GetHardwareType()));
    w.Entry("codepipeline", static_cast<int64_t>(m_overrideActive ? 1 : 0));
    w.Entry("codepipelinestate", m_overrideState);
    w.Entry("codemap", static_cast<int64_t>(m_sharedMapActive ? 1 : 0));
    w.Entry("codemapstate", m_sharedMapState);
    w.Entry("ntconnected", true);
    w.Entry("ignorent", false);
    w.FinishMap();
    return w.Finish();
  }

  void WriteImu(detail::MsgPackWriter& w, const Frame& frame) const {
    double yaw =
        m_hardware.HasIMU() ? frame.robotPoseBlue.Rotation().Z().value() : 0.0;
    double half = yaw / 2.0;
    w.StartMap(3);
    std::array<double, 4> quat{std::cos(half), 0.0, 0.0, std::sin(half)};
    w.Entry("quat", quat);
    w.Entry("yaw_offset", 0.0);
    double yawDegrees = yaw * kRadToDeg;
    std::array<double, 10> data{yawDegrees, 0.0, 0.0, yawDegrees, 0.0,
                                0.0,        0.0, 0.0, 0.0,        9.81};
    w.Entry("data", data);
    w.FinishMap();
  }

  void LogTo(wpi::telemetry::TelemetryTable& table) const {
    table.Log("cameraPose_fieldspace", m_vizCameraPose);
    table.Log("visibleTags",
              std::span<const wpi::math::Pose3d>{m_vizVisibleTags});
    table.Log("visibleTagIds", std::span<const int64_t>{m_vizVisibleTagIds});
    table.Log("robotPose", m_vizRobotPose);
    table.Log("robotPose3d", m_vizRobotPose3d);
    table.Log("mapTags", std::span<const wpi::math::Pose3d>{m_vizMapTags});
    table.Log("mapTagIds", std::span<const int64_t>{m_vizMapTagIds});
  }

  void UpdateVisualizationState(const Frame& frame) {
    RefreshMapVisualization();
    m_vizCameraPose = frame.robotPoseBlue.TransformBy(wpi::math::Transform3d{
        frame.cameraPoseRobot.Translation(), frame.cameraPoseRobot.Rotation()});
    m_vizVisibleTags.clear();
    m_vizVisibleTagIds.clear();
    m_vizVisibleTags.reserve(frame.observations.size());
    m_vizVisibleTagIds.reserve(frame.observations.size());
    for (const Observation& o : frame.observations) {
      m_vizVisibleTags.push_back(CenterToBlue(o.tag.poseFieldCenter));
      m_vizVisibleTagIds.push_back(o.tag.id);
    }
    m_vizRobotPose = frame.robotPoseBlue.ToPose2d();
    m_vizRobotPose3d = frame.robotPoseBlue;
  }

  void RefreshMapVisualization() {
    if (m_fieldMap == m_cachedVizMap) {
      return;
    }
    m_cachedVizMap = m_fieldMap;
    m_vizMapTags.clear();
    m_vizMapTagIds.clear();
    if (!m_fieldMap) {
      return;
    }
    m_vizMapTags.reserve(m_fieldMap->tags.size());
    m_vizMapTagIds.reserve(m_fieldMap->tags.size());
    for (const detail::SimTag& tag : m_fieldMap->tags) {
      m_vizMapTags.push_back(CenterToBlue(tag.poseFieldCenter));
      m_vizMapTagIds.push_back(tag.id);
    }
  }

  std::string m_name;
  std::string m_telemetryPath;
  LimelightHardware m_hardware;
  detail::SimCamera m_cameraModel;
  wpi::nt::RawPublisher m_resultsPublisher;
  wpi::nt::IntegerPublisher m_protocolPublisher;
  wpi::nt::DoubleArrayPublisher m_payloadsPublisher;
  wpi::nt::IntegerPublisher m_codePipelineEnabledPublisher;
  wpi::nt::DoublePublisher m_txPublisher;
  wpi::nt::DoublePublisher m_tyPublisher;
  wpi::nt::DoubleSubscriber m_throttleSubscriber;
  wpi::nt::DoubleSubscriber m_pipelineSubscriber;
  wpi::nt::StringSubscriber m_sharedMapSubscriber;
  wpi::nt::DoubleArraySubscriber m_cameraPoseSubscriber;
  wpi::nt::IntegerSubscriber m_codePipelineEnableSubscriber;
  wpi::nt::StringSubscriber m_codePipelineSubscriber;
  wpi::nt::IntegerSubscriber m_ignoreSharedOrientationSubscriber;
  wpi::nt::DoubleArraySubscriber m_robotOrientationSubscriber;
  wpi::nt::DoubleArraySubscriber m_sharedRobotOrientationSubscriber;
  wpi::nt::DoubleArraySubscriber m_fiducialIdFiltersSubscriber;
  wpi::nt::DoubleArraySubscriber m_fiducialOffsetSubscriber;
  wpi::nt::DoubleSubscriber m_priorityIdSubscriber;
  wpi::nt::DoubleArraySubscriber m_cropSubscriber;
  wpi::nt::DoubleArraySubscriber m_keystoneSubscriber;

  std::map<int, detail::SimPipeline> m_pipelines;
  std::map<int, FlipState> m_flipStates;
  std::mt19937_64 m_random;
  std::vector<PoseSample> m_poseHistory;

  std::shared_ptr<const detail::SimFieldMap> m_fieldMap;
  std::shared_ptr<const detail::SimFieldMap> m_explicitFieldMap;
  std::string m_lastSharedMapRaw;
  int64_t m_lastSharedMapChange = -1;
  bool m_sharedMapActive = false;
  std::string m_sharedMapState = "off";

  std::string m_lastOverrideRaw;
  std::optional<detail::SimPipeline> m_cachedOverridePipeline;
  bool m_overrideParseError = false;
  bool m_overrideActive = false;
  std::string m_overrideState = "off";

  std::optional<wpi::math::Pose3d> m_cameraPoseRobotSpace;
  double m_frameRateHz = 120.0;
  double m_maxRangeMeters = 8.0;
  double m_maxViewAngleDegrees = 75.0;
  double m_pixelNoiseSigma = 0.25;
  double m_captureLatencyMinMs = 4.0;
  double m_captureLatencyMaxMs = 8.0;
  double m_targetingLatencyMinMs = 10.0;
  double m_targetingLatencyMaxMs = 25.0;
  double m_disconnectsPerSecond = 0.0;
  double m_reconnectSeconds = 2.0;
  double m_disconnectedUntilSeconds = -std::numeric_limits<double>::infinity();
  bool m_connected = true;

  bool m_warnedNoMap = false;
  bool m_warnedNoCameraPose = false;

  int64_t m_frameIndex = 0;
  double m_lastFrameSeconds = -std::numeric_limits<double>::infinity();
  std::vector<int> m_visibleTagIds;

  wpi::math::Pose3d m_vizCameraPose;
  std::vector<wpi::math::Pose3d> m_vizVisibleTags;
  std::vector<int64_t> m_vizVisibleTagIds;
  wpi::math::Pose2d m_vizRobotPose;
  wpi::math::Pose3d m_vizRobotPose3d;
  std::vector<wpi::math::Pose3d> m_vizMapTags;
  std::vector<int64_t> m_vizMapTagIds;
  std::shared_ptr<const detail::SimFieldMap> m_cachedVizMap;
};

LimelightSim::LimelightSim(const Limelight& camera,
                           const LimelightHardware& hardware)
    : LimelightSim(camera.GetName(), hardware) {}

LimelightSim::LimelightSim(std::string_view name,
                           const LimelightHardware& hardware)
    : m_impl(std::make_unique<Impl>(name, hardware)) {}

LimelightSim::LimelightSim(LimelightSim&&) noexcept = default;
LimelightSim& LimelightSim::operator=(LimelightSim&&) noexcept = default;
LimelightSim::~LimelightSim() = default;

LimelightSim& LimelightSim::WithFieldMap(const FieldMap& map) {
  auto parsed = std::make_shared<detail::SimFieldMap>(
      detail::SimFieldMap::Parse(map.GetContents()));
  m_impl->m_explicitFieldMap = parsed;
  if (!m_impl->m_sharedMapActive) {
    m_impl->m_fieldMap = parsed;
  }
  return *this;
}

LimelightSim& LimelightSim::WithCameraPose(const wpi::math::Pose3d& pose) {
  m_impl->m_cameraPoseRobotSpace = pose;
  return *this;
}

LimelightSim& LimelightSim::WithPipeline(int index,
                                         const PipelineConfiguration& config) {
  if (index < 0 || index > 9) {
    throw std::invalid_argument("Pipeline index must be 0-9");
  }
  m_impl->m_pipelines.insert_or_assign(
      index, detail::SimPipeline::Parse(config.GetContents()));
  return *this;
}

LimelightSim& LimelightSim::ClearPipeline(int index) {
  if (index < 0 || index > 9) {
    throw std::invalid_argument("Pipeline index must be 0-9");
  }
  m_impl->m_pipelines.erase(index);
  return *this;
}

LimelightSim& LimelightSim::WithSeed(uint64_t seed) {
  m_impl->m_random.seed(seed);
  return *this;
}

LimelightSim& LimelightSim::WithMaxRange(wpi::units::meter_t distance) {
  m_impl->m_maxRangeMeters = std::max(0.1, distance.value());
  return *this;
}

LimelightSim& LimelightSim::WithMaxViewAngle(wpi::units::degree_t angle) {
  m_impl->m_maxViewAngleDegrees = std::clamp(angle.value(), 0.0, 90.0);
  return *this;
}

LimelightSim& LimelightSim::WithPixelNoise(double pixels) {
  m_impl->m_pixelNoiseSigma = std::max(0.0, pixels);
  return *this;
}

LimelightSim& LimelightSim::WithCaptureLatency(
    wpi::units::millisecond_t minLatency,
    wpi::units::millisecond_t maxLatency) {
  double lo = minLatency.value();
  double hi = maxLatency.value();
  m_impl->m_captureLatencyMinMs = std::max(0.0, std::min(lo, hi));
  m_impl->m_captureLatencyMaxMs = std::max(0.0, std::max(lo, hi));
  return *this;
}

LimelightSim& LimelightSim::WithTargetingLatency(
    wpi::units::millisecond_t minLatency,
    wpi::units::millisecond_t maxLatency) {
  double lo = minLatency.value();
  double hi = maxLatency.value();
  m_impl->m_targetingLatencyMinMs = std::max(0.0, std::min(lo, hi));
  m_impl->m_targetingLatencyMaxMs = std::max(0.0, std::max(lo, hi));
  return *this;
}

LimelightSim& LimelightSim::WithFrameRate(wpi::units::hertz_t framesPerSecond) {
  m_impl->m_frameRateHz = std::max(1.0, framesPerSecond.value());
  return *this;
}

LimelightSim& LimelightSim::WithDisconnections(
    wpi::units::hertz_t disconnectsPerSecond,
    wpi::units::second_t reconnectDuration) {
  m_impl->m_disconnectsPerSecond = std::max(0.0, disconnectsPerSecond.value());
  m_impl->m_reconnectSeconds = std::max(0.0, reconnectDuration.value());
  return *this;
}

void LimelightSim::SetConnected(bool connected) {
  m_impl->m_connected = connected;
  if (connected) {
    m_impl->m_disconnectedUntilSeconds =
        -std::numeric_limits<double>::infinity();
  }
}

LimelightSim& LimelightSim::WithTelemetryPath(std::string_view path) {
  if (path.empty()) {
    throw std::invalid_argument("Telemetry path must not be empty");
  }
  m_impl->m_telemetryPath = std::string{path};
  return *this;
}

void LimelightSim::LogTelemetry() const {
  m_impl->LogTo(wpi::telemetry::GetTable(m_impl->m_telemetryPath));
}

void LimelightSim::LogTo(wpi::telemetry::TelemetryTable& table) const {
  m_impl->LogTo(table);
}

void LimelightSim::Update(const wpi::math::Pose2d& robotPose) {
  m_impl->Update(robotPose);
}

void LimelightSim::Update(const wpi::math::Pose3d& robotPose) {
  m_impl->Update(robotPose);
}

const std::vector<int>& LimelightSim::GetVisibleTagIds() const {
  return m_impl->m_visibleTagIds;
}

}  // namespace wpi::limelight::sim
