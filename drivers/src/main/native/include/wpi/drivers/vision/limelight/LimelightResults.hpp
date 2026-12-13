// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "wpi/drivers/vision/limelight/BarcodeTarget.hpp"
#include "wpi/drivers/vision/limelight/CameraIntrinsics.hpp"
#include "wpi/drivers/vision/limelight/ClassifierTarget.hpp"
#include "wpi/drivers/vision/limelight/CounterTarget.hpp"
#include "wpi/drivers/vision/limelight/DetectorTarget.hpp"
#include "wpi/drivers/vision/limelight/FiducialTarget.hpp"
#include "wpi/drivers/vision/limelight/Geometry.hpp"
#include "wpi/drivers/vision/limelight/HardwareData.hpp"
#include "wpi/drivers/vision/limelight/IMUData.hpp"
#include "wpi/drivers/vision/limelight/OCRTarget.hpp"
#include "wpi/drivers/vision/limelight/PipelineConfigurationOverrideState.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateType.hpp"
#include "wpi/drivers/vision/limelight/RetroTarget.hpp"
#include "wpi/drivers/vision/limelight/RewindData.hpp"
#include "wpi/drivers/vision/limelight/RobotOrientationData.hpp"
#include "wpi/drivers/vision/limelight/SharedMapState.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/time.hpp"

namespace wpi::limelight {

/** NetworkTables timestamp ticks per second (nanoseconds). Divide a
 *  NetworkTables timestamp by this value to get seconds. */
inline constexpr double NT_TICKS_PER_SECOND = 1.0e9;

class Limelight;

namespace detail {
struct Decoder;
}  // namespace detail

/**
 * The complete decoded results for one frame. All fields come from one
 * MessagePack payload.
 */
class LimelightResults {
 public:
  /** True if at least one target is valid in this frame */
  bool valid = false;
  /** Legacy timestamp in milliseconds since vision-process boot */
  wpi::units::millisecond_t timestamp{0.0};
  /** Microseconds since vision-process boot */
  int64_t timestampMicros = 0;
  /** System wall-clock time in microseconds since epoch */
  int64_t systemTimestampMicros = 0;
  /** NetworkTables server time in microseconds. 0 if the camera is not
   *  connected to a server */
  int64_t ntTimestampMicros = 0;
  /** Frame counter. Starts at 0. -1 before the first frame */
  int64_t frameIndex = -1;
  /** Targeting/pipeline latency in milliseconds */
  wpi::units::millisecond_t targetingLatency{0.0};
  /** Capture latency in milliseconds */
  wpi::units::millisecond_t captureLatency{0.0};
  /** Active pipeline index */
  double pipelineIndex = -1;
  /** Active pipeline type (e.g. "pipe_fiducial") */
  std::string pipelineType;
  /** Focus metric for focus-assist */
  double focusMetric = 0;

  /** Camera-reported MegaTag1 standard deviations [x, y, z, roll, pitch, yaw]
   *  (telemetry only). */
  std::array<double, kPoseArrayLength> stdDevsMT1{};
  /** Camera-reported MegaTag2 standard deviations [x, y, z, roll, pitch, yaw]
   *  (telemetry only). */
  std::array<double, kPoseArrayLength> stdDevsMT2{};

  /** Number of AprilTags that contribute to the robot pose estimates */
  int reportedTagCount = 0;
  /** Max distance between contributing tags in meters */
  wpi::units::meter_t tagSpan{0.0};
  /** Average distance to contributing tags in meters */
  wpi::units::meter_t avgTagDistance{0.0};
  /** Average area of contributing tags (percentage of image) */
  double avgTagAreaPercent = 0;

  /** Data set by a python snapscript via llpython */
  std::vector<double> pythonOutput;

  /** Horizontal offset from crosshair to primary target in degrees */
  wpi::units::degree_t tx{0.0};
  /** Vertical offset from crosshair to primary target in degrees */
  wpi::units::degree_t ty{0.0};
  /** Horizontal offset from principal pixel to primary target in degrees */
  wpi::units::degree_t txNoCrosshair{0.0};
  /** Vertical offset from principal pixel to primary target in degrees */
  wpi::units::degree_t tyNoCrosshair{0.0};
  /** Primary target area (percentage of image, 0-100) */
  double targetAreaPercent = 0;
  /** 3D distance from camera to primary target in meters */
  wpi::units::meter_t targetDistance{0.0};

  std::vector<RetroTarget> retroTargets;
  std::vector<FiducialTarget> fiducialTargets;
  std::vector<DetectorTarget> detectorTargets;
  std::vector<ClassifierTarget> classifierTargets;
  /** Classifier results below the confidence threshold. For visualization
   *  and debugging */
  std::vector<ClassifierTarget> classifierTargetsRejected;
  std::vector<BarcodeTarget> barcodeTargets;
  std::vector<CounterTarget> counterTargets;
  std::vector<OCRTarget> ocrTargets;

  IMUData imu;
  HardwareData hardware;
  RewindData rewind;
  RobotOrientationData robotOrientation;
  CameraIntrinsics intrinsics;

  /** Image source index */
  int imageSource = 0;
  /** Hardware type identifier */
  int hardwareType = 0;
  /** UI refresh counter */
  int uiRefresh = 0;
  /** True if the camera is ignoring NetworkTables input */
  bool ignoreNT = false;
  /** True if the camera is connected to a NetworkTables server */
  bool ntConnected = false;
  /** True if the camera is running a robot-published pipeline configuration
   *  override */
  bool pipelineConfigurationOverrideActive = false;
  /** Pipeline configuration override state reported by the camera */
  PipelineConfigurationOverrideState pipelineConfigurationOverrideState =
      PipelineConfigurationOverrideState::OFF;
  /** True if the camera is localizing against the robot-published shared
   *  field map */
  bool sharedMapActive = false;
  /** Shared field map state reported by the camera */
  SharedMapState sharedMapState = SharedMapState::OFF;

  /** Time spent decoding this envelope in robot code. */
  wpi::units::millisecond_t parseLatency{0.0};
  /** Local NetworkTables time when this frame arrived (0 if not from NT). */
  wpi::units::second_t receiveTimestamp{0.0};
  /** Non-empty if the envelope failed to decode. */
  std::string error;

  /**
   * @return Seconds since this frame arrived, or positive infinity if no frame
   *         has been received yet.
   */
  wpi::units::second_t GetAge() const {
    if (receiveTimestamp.value() == 0) {
      return wpi::units::second_t{std::numeric_limits<double>::infinity()};
    }
    return wpi::units::second_t{wpi::nt::Now() / NT_TICKS_PER_SECOND} -
           receiveTimestamp;
  }

  /** @return Primary AprilTag ID, or -1 if none. */
  int GetPrimaryTagId() const {
    bool cleared = txNoCrosshair.value() == 0 && tyNoCrosshair.value() == 0 &&
                   targetAreaPercent == 0;
    return valid && !fiducialTargets.empty() && !cleared
               ? fiducialTargets[0].fiducialId
               : -1;
  }

  /** @return Total number of retro, fiducial, detector, classifier, and
   *          barcode targets. Counter and OCR results are not included */
  int GetTargetCount() const {
    return static_cast<int>(retroTargets.size() + fiducialTargets.size() +
                            detectorTargets.size() + classifierTargets.size() +
                            barcodeTargets.size());
  }

  /** @return MegaTag1 robot pose in field space. The origin is the field center
   */
  wpi::math::Pose3d GetRobotPoseMT1() const { return ToPose3d(robotPoseMT1); }

  /** @return MegaTag2 robot pose in field space. The origin is the field center
   */
  wpi::math::Pose3d GetRobotPoseMT2() const { return ToPose3d(robotPoseMT2); }

  /** @return The full 3D robot pose for the given estimate type. The type
   *          selects the origin and the algorithm */
  wpi::math::Pose3d GetRobotPose(PoseEstimateType type) const {
    switch (type) {
      case PoseEstimateType::MT1_WPIBLUE:
        return ToPose3d(robotPoseMT1WpiBlue);
      case PoseEstimateType::MT1_WPIRED:
        return ToPose3d(robotPoseMT1WpiRed);
      case PoseEstimateType::MT1_CENTERED:
        return ToPose3d(robotPoseMT1);
      case PoseEstimateType::MT2_WPIBLUE:
        return ToPose3d(robotPoseMT2WpiBlue);
      case PoseEstimateType::MT2_WPIRED:
        return ToPose3d(robotPoseMT2WpiRed);
      case PoseEstimateType::MT2_CENTERED:
        return ToPose3d(robotPoseMT2);
      default:
        return wpi::math::Pose3d{};
    }
  }

  /** @return Camera pose in robot space. */
  wpi::math::Pose3d GetCameraPoseRobotSpace() const {
    return ToPose3d(cameraPoseRobotSpace);
  }

 private:
  friend class wpi::limelight::Limelight;
  friend struct detail::Decoder;
  std::array<double, kPoseArrayLength> robotPoseMT1{};
  std::array<double, kPoseArrayLength> robotPoseMT1WpiRed{};
  std::array<double, kPoseArrayLength> robotPoseMT1WpiBlue{};
  std::array<double, kPoseArrayLength> robotPoseMT2{};
  std::array<double, kPoseArrayLength> robotPoseMT2WpiRed{};
  std::array<double, kPoseArrayLength> robotPoseMT2WpiBlue{};
  std::array<double, kPoseArrayLength> cameraPoseRobotSpace{};
  bool fromLiveSubscriber = false;
};

}  // namespace wpi::limelight
