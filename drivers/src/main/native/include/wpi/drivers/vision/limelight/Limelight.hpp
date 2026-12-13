// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "wpi/datalog/DataLog.hpp"
#include "wpi/drivers/vision/limelight/BarcodeTarget.hpp"
#include "wpi/drivers/vision/limelight/CameraIntrinsics.hpp"
#include "wpi/drivers/vision/limelight/ClassifierTarget.hpp"
#include "wpi/drivers/vision/limelight/CounterTarget.hpp"
#include "wpi/drivers/vision/limelight/DetectorTarget.hpp"
#include "wpi/drivers/vision/limelight/DownscaleOverride.hpp"
#include "wpi/drivers/vision/limelight/FiducialTarget.hpp"
#include "wpi/drivers/vision/limelight/FieldMap.hpp"
#include "wpi/drivers/vision/limelight/Geometry.hpp"
#include "wpi/drivers/vision/limelight/HardwareData.hpp"
#include "wpi/drivers/vision/limelight/IMUData.hpp"
#include "wpi/drivers/vision/limelight/IMUMode.hpp"
#include "wpi/drivers/vision/limelight/LEDMode.hpp"
#include "wpi/drivers/vision/limelight/LimelightResults.hpp"
#include "wpi/drivers/vision/limelight/LimelightTarget.hpp"
#include "wpi/drivers/vision/limelight/LoadStatus.hpp"
#include "wpi/drivers/vision/limelight/OCRTarget.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfiguration.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfigurationOverrideState.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimate.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateConfig.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateType.hpp"
#include "wpi/drivers/vision/limelight/RetroTarget.hpp"
#include "wpi/drivers/vision/limelight/RewindData.hpp"
#include "wpi/drivers/vision/limelight/RobotOrientationData.hpp"
#include "wpi/drivers/vision/limelight/SharedMapState.hpp"
#include "wpi/drivers/vision/limelight/Status.hpp"
#include "wpi/drivers/vision/limelight/TelemetryMode.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Rotation2d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/nt/RawTopic.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/time.hpp"
#include "wpi/util/SymbolExports.hpp"

namespace wpi::limelight {

/**
 * Interface to one Limelight camera or Systemcore vision instance over
 * NetworkTables. All 3D data uses right-handed NWU (x forward, y left, z up).
 * Use from a single thread (the robot loop).
 */
class WPILIB_DLLEXPORT Limelight {
 public:
  /** Default stale frame threshold. */
  static constexpr wpi::units::second_t STALE_FRAME_SECONDS{0.25};

  /** Maximum size in bytes of a pipeline configuration override. */
  static constexpr size_t MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES = 4096;

  /** Maximum size in bytes of a shared field map. */
  static constexpr size_t MAX_SHARED_MAP_BYTES = 262144;

  /** Highest camera protocol version ("protover") this library supports. */
  static constexpr int SUPPORTED_PROTOCOL_VERSION = 1;

  /** Systemcore USB port 0 vision instance name. */
  static constexpr std::string_view SYSTEMCORE_USB0 = "limelightsc0";
  /** Systemcore USB port 1 vision instance name. */
  static constexpr std::string_view SYSTEMCORE_USB1 = "limelightsc1";
  /** Systemcore USB port 2 vision instance name. */
  static constexpr std::string_view SYSTEMCORE_USB2 = "limelightsc2";
  /** Systemcore USB port 3 vision instance name. */
  static constexpr std::string_view SYSTEMCORE_USB3 = "limelightsc3";

  /** Root telemetry table (`limelight_telemetry/<name>/`). */
  static constexpr std::string_view TELEMETRY_TABLE = "limelight_telemetry";

  /** Creates an interface to the default "limelight" camera. */
  Limelight();

  /** Creates an interface to the camera with the given NetworkTables name. */
  explicit Limelight(std::string_view name);

  /** Creates an interface and overrides the camera pose in robot space. */
  Limelight(std::string_view name,
            const wpi::math::Pose3d& cameraPoseRobotSpace);

  /** Creates an interface and overrides the camera pose in robot space. */
  Limelight(std::string_view name, wpi::units::meter_t forward,
            wpi::units::meter_t left, wpi::units::meter_t up,
            wpi::units::degree_t roll, wpi::units::degree_t pitch,
            wpi::units::degree_t yaw);

  Limelight(const Limelight&) = delete;
  Limelight& operator=(const Limelight&) = delete;
  Limelight(Limelight&&) noexcept;
  Limelight& operator=(Limelight&&) noexcept;

  /** Releases NetworkTables subscriptions and unpublishes telemetry topics. */
  ~Limelight();

  /** Sets the maximum frame age before GetStatus() reports Status::STALE. */
  Limelight& WithStaleFrameThreshold(wpi::units::second_t seconds);

  /** Sets filtering and standard-deviation config for MegaTag1 estimates. */
  Limelight& WithPoseEstimateConfigMT1(const PoseEstimateConfig& config);

  /** Sets filtering and standard-deviation config for MegaTag2 estimates. */
  Limelight& WithPoseEstimateConfigMT2(const PoseEstimateConfig& config);

  /**
   * Sets the automatic telemetry mode under TELEMETRY_TABLE. In
   * TelemetryMode::LOG_ONLY, writes to wpi::DataLogManager::GetLog() (which
   * starts DataLogManager if not already started); use
   * WithTelemetry(wpi::log::DataLog&) to write directly without touching
   * DataLogManager.
   */
  Limelight& WithTelemetry(TelemetryMode mode);

  /**
   * Switches telemetry to TelemetryMode::LOG_ONLY writing directly to the given
   * DataLog without starting DataLogManager. The log must outlive this camera.
   */
  Limelight& WithTelemetry(wpi::log::DataLog& log);

  /** Returns the camera's NetworkTables name. */
  const std::string& GetName() const;

  /** Returns the camera's protocol version, or 0 if unknown. */
  int GetProtocolVersion() const;

  // ---- Results ----

  /**
   * Returns the latest decoded results envelope, caching until a new frame
   * arrives. Does not consume the frame queue.
   */
  LimelightResults GetLatestResults() const;

  /**
   * Decodes raw MessagePack bytes without a receive timestamp (never throws;
   * errors are reported in LimelightResults::error).
   */
  static LimelightResults Decode(std::span<const uint8_t> envelope);

  /**
   * Decodes raw MessagePack bytes with its NetworkTables receive timestamp.
   *
   * @param envelope Raw MessagePack results payload
   * @param receiveTimestampNanos NetworkTables receive time in nanoseconds
   */
  static LimelightResults Decode(std::span<const uint8_t> envelope,
                                 int64_t receiveTimestampNanos);

  /** Returns the current camera health status. */
  Status GetStatus() const;

  /** Returns true if the camera has sent a fresh frame within the stale limit.
   */
  bool IsConnected() const;

  /** Returns true if connected with a fresh frame and at least one target. */
  bool HasTarget() const;

  /** Returns horizontal offset from crosshair to primary target. */
  wpi::units::degree_t GetTX() const;

  /** Returns vertical offset from crosshair to primary target. */
  wpi::units::degree_t GetTY() const;

  /** Returns horizontal offset from principal pixel to primary target. */
  wpi::units::degree_t GetTXNoCrosshair() const;

  /** Returns vertical offset from principal pixel to primary target. */
  wpi::units::degree_t GetTYNoCrosshair() const;

  /** Returns primary target area as a percentage of the image (0-100). */
  double GetTargetAreaPercent() const;

  /** Returns 3D distance from camera to primary fiducial target, or 0. */
  wpi::units::meter_t GetTargetDistance() const;

  /** Returns the primary AprilTag ID, or -1 if none. */
  int GetPrimaryTagId() const;

  /** Returns the total number of detected targets in the latest frame. */
  int GetTargetCount() const;

  /** Returns the active pipeline index (0-9), or -1 before the first frame. */
  int GetCurrentPipelineIndex() const;

  /** Returns the active pipeline type string (e.g. "pipe_fiducial"). */
  std::string GetCurrentPipelineType() const;

  /** Returns targeting/pipeline latency. */
  wpi::units::millisecond_t GetTargetingLatency() const;

  /** Returns capture latency. */
  wpi::units::millisecond_t GetCaptureLatency() const;

  /** Returns IMU state from the latest frame. */
  IMUData GetIMUData() const;

  /** Returns camera frame rate in frames per second. */
  double GetFPS() const;

  /** Returns hardware/system telemetry from the latest frame. */
  HardwareData GetHardwareData() const;

  /** Returns active camera intrinsics scaled to the processing resolution. */
  CameraIntrinsics GetCameraIntrinsics() const;

  /** Returns true if the camera is using a custom uploaded calibration. */
  bool IsUsingCustomCalibration() const;

  /** Returns data published by a Python SnapScript via llpython. */
  std::vector<double> GetPythonScriptData() const;

  // ---- Pose Estimates ----

  /**
   * Returns the pose estimate of the given type from the newest frame. This
   * getter can return the same frame more than once; prefer
   * ReadAcceptedPoseEstimates() for pose-estimator fusion.
   */
  PoseEstimate GetPoseEstimate(PoseEstimateType type) const;

  // ---- Queue reads ----

  /**
   * Decodes and returns all buffered frames since the last queue read (oldest
   * first). Use only one queue-reading method per camera.
   */
  std::vector<LimelightResults> ReadResultsQueue();

  /**
   * Consumes the frame queue and returns one pose estimate per frame (oldest
   * first), including rejected estimates.
   */
  std::vector<PoseEstimate> ReadPoseEstimateQueue(PoseEstimateType type);

  /**
   * Consumes the frame queue and returns only pose estimates that passed
   * validation and filtering (oldest first).
   */
  std::vector<PoseEstimate> ReadAcceptedPoseEstimates(PoseEstimateType type);

  /**
   * Returns the newest raw MessagePack envelope and its NetworkTables receive
   * timestamp in nanoseconds without consuming the queue.
   */
  wpi::nt::TimestampedRaw GetLatestRawFrame() const;

  /** Consumes and returns all buffered raw envelopes without decoding. */
  std::vector<wpi::nt::TimestampedRaw> ReadRawFrameQueue();

  /** Returns the 3D robot pose for the given estimate type. */
  wpi::math::Pose3d GetRobotPose(PoseEstimateType type) const;

  /** Returns the camera pose in robot space. */
  wpi::math::Pose3d GetCameraPoseRobotSpace() const;

  /** Builds and filters a pose estimate of the given type from one frame. */
  PoseEstimate GetPoseEstimate(PoseEstimateType type,
                               const LimelightResults& results) const;

  // ---- Control ----

  /** Switches to the given pipeline index (0-9). */
  void SetPipelineIndex(int pipelineIndex);

  /**
   * Publishes a pipeline configuration override and flushes NetworkTables.
   * Invalid configurations are ignored with a warning.
   */
  void SetPipelineConfigurationOverride(const PipelineConfiguration& config,
                                        bool enable = true);

  /** Clears the pipeline configuration override and flushes NetworkTables. */
  void ClearPipelineConfigurationOverride();

  /** Enables or disables the published pipeline configuration override. */
  void SetUsePipelineConfigurationOverride(bool use);

  /** Returns true if the camera reports the pipeline override is active. */
  bool IsPipelineConfigurationOverrideEnabled() const;

  /** Returns the pipeline configuration override state from the latest frame.
   */
  PipelineConfigurationOverrideState GetPipelineConfigurationOverrideState()
      const;

  /** Returns true if the camera is localizing with the shared field map. */
  bool IsSharedMapActive() const;

  /** Returns the shared field map state from the latest frame. */
  SharedMapState GetSharedMapState() const;

  /** Publishes a shared field map for all cameras and flushes NetworkTables. */
  static void SetSharedMap(const FieldMap& fieldMap);

  /** Clears the shared field map and flushes NetworkTables. */
  static void ClearSharedMap();

  /** Sets the priority AprilTag ID for targeting. */
  void SetPriorityTagIdOverride(int id);

  /** Clears the priority AprilTag ID override. */
  void ClearPriorityTagIdOverride();

  /** Sets the LED mode. */
  void SetLEDMode(LEDMode mode);

  /** Sets the normalized crop window (-1 to 1 on each axis). */
  void SetCropWindowOverride(double cropXMin, double cropXMax, double cropYMin,
                             double cropYMax);

  /** Clears the crop window override. */
  void ClearCropWindowOverride();

  /** Sets horizontal and vertical crop keystone (-0.95 to 0.95). */
  void SetKeystoneOverride(double horizontal, double vertical);

  /** Clears the keystone override. */
  void ClearKeystoneOverride();

  /** Sets the 3D targeting point offset in target space (forward, left, up). */
  void SetFiducial3DOffsetOverride(wpi::units::meter_t forward,
                                   wpi::units::meter_t left,
                                   wpi::units::meter_t up);

  /** Sets the 3D targeting point offset in target space. */
  void SetFiducial3DOffsetOverride(const wpi::math::Translation3d& offset);

  /** Clears the fiducial 3D offset override. */
  void ClearFiducial3DOffsetOverride();

  /**
   * Sets this camera's individual robot yaw for MegaTag2 and opts it out of
   * SetSharedRobotOrientation(). Prefer SetSharedRobotOrientation() on most
   * robots.
   */
  void SetRobotOrientation(wpi::units::degree_t yaw, bool flush);

  /**
   * Sets this camera's individual full robot orientation for MegaTag2 and opts
   * it out of SetSharedRobotOrientation().
   */
  void SetRobotOrientation(wpi::units::degree_t yaw,
                           wpi::units::degrees_per_second_t yawRate,
                           wpi::units::degree_t pitch,
                           wpi::units::degrees_per_second_t pitchRate,
                           wpi::units::degree_t roll,
                           wpi::units::degrees_per_second_t rollRate,
                           bool flush);

  /** Sets whether this camera follows SetSharedRobotOrientation(). */
  void SetUseSharedOrientation(bool useShared);

  /**
   * Publishes field-space robot yaw for MegaTag2 on the shared table and
   * flushes NetworkTables.
   */
  static void SetSharedRobotOrientation(wpi::units::degree_t yaw);

  /**
   * Publishes field-space robot heading for MegaTag2 on the shared table and
   * flushes NetworkTables.
   */
  static void SetSharedRobotOrientation(const wpi::math::Rotation2d& yaw);

  /**
   * Publishes full robot orientation for MegaTag2 on the shared table and
   * flushes NetworkTables.
   */
  static void SetSharedRobotOrientation(
      wpi::units::degree_t yaw, wpi::units::degrees_per_second_t yawRate,
      wpi::units::degree_t pitch, wpi::units::degrees_per_second_t pitchRate,
      wpi::units::degree_t roll, wpi::units::degrees_per_second_t rollRate);

  /** Configures the robot-yaw source for MegaTag2 localization. */
  void SetIMUMode(IMUMode mode);

  /** Configures the complementary filter alpha for IMU assist modes. */
  void SetIMUAssistAlpha(double alpha);

  /** Sets the number of frames to skip between processed frames. */
  void SetThrottle(int throttle);

  /** Overrides the valid AprilTag IDs used for localization. */
  void SetFiducialIdFiltersOverride(std::span<const int> validIDs);

  /** Clears the AprilTag ID filter override. */
  void ClearFiducialIdFiltersOverride();

  /** Overrides the AprilTag detector downscaling factor. */
  void SetFiducialDownscalingOverride(DownscaleOverride downscale);

  /** Clears the AprilTag downscaling override. */
  void ClearFiducialDownscalingOverride();

  /** Overrides the camera pose in robot space. All zeros clears the override.
   */
  void SetCameraPoseRobotSpaceOverride(wpi::units::meter_t forward,
                                       wpi::units::meter_t left,
                                       wpi::units::meter_t up,
                                       wpi::units::degree_t roll,
                                       wpi::units::degree_t pitch,
                                       wpi::units::degree_t yaw, bool flush);

  /** Overrides the camera pose in robot space. All zeros clears the override.
   */
  void SetCameraPoseRobotSpaceOverride(
      const wpi::math::Pose3d& cameraPoseRobotSpace, bool flush);

  /** Clears the camera pose override and flushes NetworkTables. */
  void ClearCameraPoseRobotSpaceOverride();

  /** Sends numeric data to a running Python SnapScript via llrobot. */
  void SetPythonScriptData(std::span<const double> outgoingPythonData);

  /** Triggers a rate-limited snapshot capture. */
  void TriggerSnapshot();

  /** Resets the object counter of a counter pipeline to zero. */
  void ResetCounter();

  /** Enables or pauses rewind buffer recording. */
  void SetRewindEnabled(bool enabled);

  /** Triggers a rewind capture of up to 165 seconds. */
  void TriggerRewindCapture(wpi::units::second_t duration);

  /** Flushes the default NetworkTables instance immediately. */
  static void FlushNT();

 private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

}  // namespace wpi::limelight
