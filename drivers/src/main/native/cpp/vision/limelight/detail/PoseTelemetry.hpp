// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "PoseEstimateTypeUtil.hpp"
#include "wpi/datalog/DataLog.hpp"
#include "wpi/drivers/vision/limelight/Geometry.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimate.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateConfig.hpp"
#include "wpi/drivers/vision/limelight/PoseEstimateType.hpp"
#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/geometry/Pose3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/struct/Pose2dStruct.hpp"
#include "wpi/math/geometry/struct/Pose3dStruct.hpp"
#include "wpi/nt/DoubleArrayTopic.hpp"
#include "wpi/nt/NetworkTable.hpp"
#include "wpi/nt/StringTopic.hpp"
#include "wpi/nt/StructArrayTopic.hpp"

namespace wpi::limelight::detail {

// Publishes Pose2d/Pose3d structs (and Field2d arrays on NT) to either NT4 or
// directly to a WPILib DataLog.
class PoseTelemetry {
 public:
  PoseTelemetry(wpi::nt::NetworkTable& telemetryTable,
                wpi::nt::NetworkTable& fieldTable,
                const std::string& cameraName, PoseEstimateType type)
      : m_useNt(true) {
    std::string typeName{PoseEstimateTypeName(type)};
    std::string prefix = typeName + "/";
    m_accepted =
        telemetryTable
            .GetStructArrayTopic<wpi::math::Pose2d>(prefix + "accepted")
            .Publish();
    m_rejected =
        telemetryTable
            .GetStructArrayTopic<wpi::math::Pose2d>(prefix + "rejected")
            .Publish();
    m_cameraPoseField = telemetryTable
                            .GetStructArrayTopic<wpi::math::Pose3d>(
                                prefix + "cameraPose_fieldspace")
                            .Publish();
    m_rejectionReasons =
        telemetryTable.GetStringTopic(prefix + "rejectionReasons").Publish();
    m_fieldAccepted =
        fieldTable.GetDoubleArrayTopic(cameraName + "-" + typeName).Publish();
    m_fieldRejected =
        fieldTable
            .GetDoubleArrayTopic(cameraName + "-" + typeName + "-rejected")
            .Publish();
  }

  PoseTelemetry(wpi::log::DataLog& log, std::string_view telemetryRoot,
                const std::string& cameraName, PoseEstimateType type)
      : m_useNt(false) {
    std::string prefix = "/" + std::string{telemetryRoot} + "/" + cameraName +
                         "/" + std::string{PoseEstimateTypeName(type)} + "/";
    m_acceptedLog.emplace(log, prefix + "accepted");
    m_rejectedLog.emplace(log, prefix + "rejected");
    m_cameraPoseFieldLog.emplace(log, prefix + "cameraPose_fieldspace");
    m_rejectionReasonsLog.emplace(log, prefix + "rejectionReasons");
  }

  void Publish(const PoseEstimate& estimate,
               std::span<const double> cameraPoseRobotSpace) {
    bool drawRejected =
        estimate.fieldedTagCount > 0 && estimate.rejectionFlags != 0 &&
        (estimate.rejectionFlags & PoseEstimateConfig::REJECT_MISSING_POSE) ==
            0 &&
        std::isfinite(estimate.pose.X().value()) &&
        std::isfinite(estimate.pose.Y().value()) &&
        std::isfinite(estimate.pose.Rotation().Radians().value());
    std::span<const wpi::math::Pose2d> onePose{&estimate.pose, 1};
    std::span<const wpi::math::Pose2d> noPoses{};
    std::span<const wpi::math::Pose3d> noPoses3d{};
    wpi::math::Pose3d cameraField;
    bool hasCameraField = false;
    if (estimate.IsValid() && IsFinitePoseArray(cameraPoseRobotSpace)) {
      wpi::math::Pose3d cameraRobot = ToPose3d(cameraPoseRobotSpace);
      cameraField =
          wpi::math::Pose3d{estimate.pose}.TransformBy(wpi::math::Transform3d{
              cameraRobot.Translation(), cameraRobot.Rotation()});
      hasCameraField = true;
    }
    std::span<const wpi::math::Pose3d> cameraSpan =
        hasCameraField ? std::span<const wpi::math::Pose3d>{&cameraField, 1}
                       : noPoses3d;
    std::string reasons =
        PoseEstimateConfig::DescribeRejection(estimate.rejectionFlags);
    if (m_useNt) {
      if (estimate.IsValid()) {
        m_accepted.Set(onePose);
        m_hasAccepted = true;
      } else if (m_hasAccepted) {
        m_accepted.Set(noPoses);
        m_hasAccepted = false;
      }
      if (hasCameraField) {
        m_cameraPoseField.Set(cameraSpan);
        m_hasCameraPose = true;
      } else if (m_hasCameraPose) {
        m_cameraPoseField.Set(noPoses3d);
        m_hasCameraPose = false;
      }
      if (drawRejected) {
        m_rejected.Set(onePose);
        m_hasRejected = true;
      } else if (m_hasRejected) {
        m_rejected.Set(noPoses);
        m_hasRejected = false;
      }
      m_rejectionReasons.Set(reasons);
      std::array<double, 3> fieldPose = FieldPose(estimate.pose);
      std::span<const double> noDoubles{};
      m_fieldAccepted.Set(
          estimate.IsValid() ? std::span<const double>{fieldPose} : noDoubles);
      m_fieldRejected.Set(drawRejected ? std::span<const double>{fieldPose}
                                       : noDoubles);
    } else {
      m_acceptedLog->Update(estimate.IsValid() ? onePose : noPoses);
      m_cameraPoseFieldLog->Update(cameraSpan);
      m_rejectedLog->Update(drawRejected ? onePose : noPoses);
      m_rejectionReasonsLog->Update(reasons);
    }
  }

  void Clear() {
    if (m_useNt) {
      if (m_hasAccepted) {
        m_accepted.Set({});
        m_hasAccepted = false;
      }
      if (m_hasCameraPose) {
        m_cameraPoseField.Set(std::span<const wpi::math::Pose3d>{});
        m_hasCameraPose = false;
      }
      if (m_hasRejected) {
        m_rejected.Set(std::span<const wpi::math::Pose2d>{});
        m_hasRejected = false;
      }
      m_rejectionReasons.Set("");
      m_fieldAccepted.Set({});
      m_fieldRejected.Set(std::span<const double>{});
    } else {
      m_acceptedLog->Update(std::span<const wpi::math::Pose2d>{});
      m_cameraPoseFieldLog->Update(std::span<const wpi::math::Pose3d>{});
      m_rejectedLog->Update(std::span<const wpi::math::Pose2d>{});
      m_rejectionReasonsLog->Update("");
    }
  }

 private:
  static bool IsFinitePoseArray(std::span<const double> pose) {
    if (pose.size() < kPoseArrayLength) {
      return false;
    }
    for (size_t i = 0; i < kPoseArrayLength; i++) {
      if (!std::isfinite(pose[i])) {
        return false;
      }
    }
    return true;
  }

  static std::array<double, 3> FieldPose(const wpi::math::Pose2d& pose) {
    return {pose.X().value(), pose.Y().value(),
            pose.Rotation().Degrees().value()};
  }

  bool m_useNt;
  bool m_hasAccepted{false};
  bool m_hasCameraPose{false};
  bool m_hasRejected{false};
  wpi::nt::StructArrayPublisher<wpi::math::Pose2d> m_accepted;
  wpi::nt::StructArrayPublisher<wpi::math::Pose3d> m_cameraPoseField;
  wpi::nt::StructArrayPublisher<wpi::math::Pose2d> m_rejected;
  wpi::nt::StringPublisher m_rejectionReasons;
  wpi::nt::DoubleArrayPublisher m_fieldAccepted;
  wpi::nt::DoubleArrayPublisher m_fieldRejected;

  std::optional<wpi::log::StructArrayLogEntry<wpi::math::Pose2d>> m_acceptedLog;
  std::optional<wpi::log::StructArrayLogEntry<wpi::math::Pose3d>>
      m_cameraPoseFieldLog;
  std::optional<wpi::log::StructArrayLogEntry<wpi::math::Pose2d>> m_rejectedLog;
  std::optional<wpi::log::StringLogEntry> m_rejectionReasonsLog;
};

}  // namespace wpi::limelight::detail
