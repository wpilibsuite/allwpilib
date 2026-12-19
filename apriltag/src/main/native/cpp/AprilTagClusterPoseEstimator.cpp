// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/apriltag/AprilTagClusterPoseEstimator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

#include <Eigen/Core>
#include <opencv2/calib3d.hpp>

#include "wpi/apriltag/AprilTagDetection.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/length.hpp"

using namespace wpi::apriltag;

static AprilTagPoseEstimate FailedEstimate() {
  return {wpi::math::Transform3d{}, wpi::math::Transform3d{},
          std::numeric_limits<double>::infinity(),
          std::numeric_limits<double>::infinity()};
}

static wpi::math::Transform3d TransformFromPnP(const cv::Mat& rvec,
                                               const cv::Mat& tvec) {
  cv::Mat rmat;
  cv::Rodrigues(rvec, rmat);
  cv::Mat rmat64;
  cv::Mat tvec64;
  rmat.convertTo(rmat64, CV_64F);
  tvec.convertTo(tvec64, CV_64F);

  Eigen::Matrix3d rotation;
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 3; ++col) {
      rotation(row, col) = rmat64.at<double>(row, col);
    }
  }
  const double* t = tvec64.ptr<double>();
  return wpi::math::Transform3d{
      wpi::math::Translation3d{wpi::units::meter_t{t[0]},
                               wpi::units::meter_t{t[1]},
                               wpi::units::meter_t{t[2]}},
      wpi::math::Rotation3d{rotation}};
}

AprilTagPoseEstimate AprilTagClusterPoseEstimator::Estimate(
    std::span<const AprilTagDetection* const> detections,
    const std::map<int, wpi::math::Pose3d>& tagPoses) const {
  std::vector<int> ids;
  std::vector<std::array<double, 8>> corners;
  ids.reserve(detections.size());
  corners.reserve(detections.size());
  for (const AprilTagDetection* detection : detections) {
    if (!detection) {
      throw std::invalid_argument("detections cannot contain null");
    }
    ids.emplace_back(detection->GetId());
    detection->GetCorners(corners.emplace_back());
  }
  return Estimate(ids, corners, tagPoses);
}

AprilTagPoseEstimate AprilTagClusterPoseEstimator::Estimate(
    std::span<const int> ids, std::span<const std::array<double, 8>> corners,
    const std::map<int, wpi::math::Pose3d>& tagPoses) const {
  if (ids.size() != corners.size()) {
    throw std::invalid_argument("ids and corners must be the same length");
  }

  const Config& config = GetConfig();

  auto h = config.tagSize / 2;
  const std::array<wpi::math::Translation3d, 4> cornerOffsets{
      wpi::math::Translation3d{0_m, -h, -h},
      wpi::math::Translation3d{0_m, h, -h},
      wpi::math::Translation3d{0_m, h, h},
      wpi::math::Translation3d{0_m, -h, h},
  };

  std::vector<cv::Point3d> objectPoints;
  std::vector<cv::Point2d> imagePoints;
  const wpi::math::Pose3d* singleTagPose = nullptr;
  for (size_t k = 0; k < ids.size(); ++k) {
    auto it = tagPoses.find(ids[k]);
    if (it == tagPoses.end()) {
      continue;
    }
    const wpi::math::Pose3d& tagPose = it->second;
    singleTagPose = &tagPose;
    const auto& c = corners[k];
    for (int i = 0; i < 4; ++i) {
      wpi::math::Translation3d p =
          tagPose.Translation() + cornerOffsets[i].RotateBy(tagPose.Rotation());
      objectPoints.emplace_back(p.X().value(), p.Y().value(), p.Z().value());
      imagePoints.emplace_back(c[2 * i], c[2 * i + 1]);
    }
  }
  if (objectPoints.empty()) {
    return FailedEstimate();
  }
  if (objectPoints.size() != 4) {
    singleTagPose = nullptr;
  }

  // With one tag, solve for the tag's own square frame and map the result
  // into the tag poses' frame afterwards. IPPE_SQUARE needs the corners in
  // that canonical layout, and unlike SQPnP it returns both poses a single
  // planar square can be seen from, which the ambiguity depends on.
  if (singleTagPose) {
    double hm = h.value();
    objectPoints = {{-hm, hm, 0}, {hm, hm, 0}, {hm, -hm, 0}, {-hm, -hm, 0}};
  }

  cv::Matx33d cameraMatrix{config.fx, 0,         config.cx,  //
                           0,         config.fy, config.cy,  //
                           0,         0,         1};
  std::vector<cv::Mat> rvecs;
  std::vector<cv::Mat> tvecs;
  cv::Mat reprojectionError;

  int solutions;
  try {
    solutions = cv::solvePnPGeneric(
        objectPoints, imagePoints, cameraMatrix, cv::noArray(), rvecs, tvecs,
        false, singleTagPose ? cv::SOLVEPNP_IPPE_SQUARE : cv::SOLVEPNP_SQPNP,
        cv::noArray(), cv::noArray(), reprojectionError);
  } catch (const cv::Exception&) {
    // OpenCV rejects degenerate inputs (e.g., coincident image points) by
    // throwing; report those like any other failed solve.
    return FailedEstimate();
  }
  if (solutions < 1) {
    return FailedEstimate();
  }

  std::vector<double> errors;
  if (!reprojectionError.empty()) {
    cv::Mat errors64;
    reprojectionError.convertTo(errors64, CV_64F);
    errors.assign(errors64.begin<double>(), errors64.end<double>());
  }

  // Guard against OpenCV returning a non-finite solution instead of failing:
  // drop any candidate whose pose or error isn't finite.
  struct Candidate {
    wpi::math::Transform3d pose;
    double error;
  };
  // For a single tag, the solve gives the camera-to-square transform. Compose
  // it with square-to-tag and tag-to-origin to get camera-to-origin.
  wpi::math::Transform3d squareToOrigin;
  if (singleTagPose) {
    // The square frame's X, Y and Z axes are the tag frame's Y, -Z and -X:
    // see cornerOffsets above and the square corners passed to the solve.
    Eigen::Matrix3d tagFromSquare;
    tagFromSquare << 0, 0, -1,  //
        1, 0, 0,                //
        0, -1, 0;
    const wpi::math::Transform3d tagToSquare{wpi::math::Translation3d{},
                                             wpi::math::Rotation3d{tagFromSquare}};
    const wpi::math::Transform3d originToTag{singleTagPose->Translation(),
                                             singleTagPose->Rotation()};
    squareToOrigin = tagToSquare.Inverse() + originToTag.Inverse();
  }

  std::vector<Candidate> candidates;
  for (int i = 0; i < solutions; ++i) {
    double error = static_cast<size_t>(i) < errors.size() ? errors[i] : 0;
    if (!std::isfinite(error) || !cv::checkRange(rvecs[i]) ||
        !cv::checkRange(tvecs[i])) {
      continue;
    }
    candidates.push_back(
        {TransformFromPnP(rvecs[i], tvecs[i]) + squareToOrigin, error});
  }
  std::stable_sort(
      candidates.begin(), candidates.end(),
      [](const Candidate& a, const Candidate& b) { return a.error < b.error; });

  if (candidates.empty()) {
    return FailedEstimate();
  }
  if (candidates.size() < 2) {
    return {candidates[0].pose, wpi::math::Transform3d{}, candidates[0].error,
            std::numeric_limits<double>::infinity()};
  }
  return {candidates[0].pose, candidates[1].pose, candidates[0].error,
          candidates[1].error};
}
