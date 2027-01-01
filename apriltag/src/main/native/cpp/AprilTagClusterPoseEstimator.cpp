// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/apriltag/AprilTagClusterPoseEstimator.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <stdexcept>
#include <utility>
#include <vector>

#include <Eigen/Core>
#include <opencv2/calib3d.hpp>

#include "wpi/apriltag/AprilTagDetection.hpp"
#include "wpi/math/geometry/Quaternion.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"

using namespace wpi::apriltag;

// How far tag corners can be from a common plane, in meters, and still be
// solved as coplanar. At typical ranges, an offset this small moves the corners
// in the image by less than the detection noise, so it can't be relied on to
// tell a planar target's two possible poses apart.
static constexpr double kCoplanarTolerance = 1e-3;

// Refined poses whose rotations differ by less than this are the same solution.
static constexpr wpi::units::radian_t kSamePoseTolerance = 1_deg;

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

static bool IsFinite(const wpi::math::Transform3d& transform) {
  const wpi::math::Quaternion& q = transform.Rotation().GetQuaternion();
  return std::isfinite(transform.X().value()) &&
         std::isfinite(transform.Y().value()) &&
         std::isfinite(transform.Z().value()) && std::isfinite(q.W()) &&
         std::isfinite(q.X()) && std::isfinite(q.Y()) && std::isfinite(q.Z());
}

// Refines a solved pose to minimize its reprojection error, updating rvec, tvec
// and error. Leaves them alone if that doesn't improve the pose.
static void RefinePose(const std::vector<cv::Point3d>& objectPoints,
                       const std::vector<cv::Point2d>& imagePoints,
                       const cv::Matx33d& cameraMatrix, cv::Mat& rvec,
                       cv::Mat& tvec, double& error) {
  cv::Mat refinedRvec = rvec.clone();
  cv::Mat refinedTvec = tvec.clone();
  double refinedError;
  try {
    cv::solvePnPRefineLM(objectPoints, imagePoints, cameraMatrix, cv::noArray(),
                         refinedRvec, refinedTvec);
    std::vector<cv::Point2d> projected;
    cv::projectPoints(objectPoints, refinedRvec, refinedTvec, cameraMatrix,
                      cv::noArray(), projected);
    // Same definition of reprojection error as solvePnPGeneric
    refinedError = cv::norm(projected, imagePoints, cv::NORM_L2) /
                   std::sqrt(2.0 * projected.size());
  } catch (const cv::Exception&) {
    return;
  }
  // False if refinedError is NaN
  if (refinedError < error) {
    rvec = refinedRvec;
    tvec = refinedTvec;
    error = refinedError;
  }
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
  const wpi::math::Pose3d* firstTagPose = nullptr;
  for (size_t k = 0; k < ids.size(); ++k) {
    auto it = tagPoses.find(ids[k]);
    if (it == tagPoses.end()) {
      continue;
    }
    const wpi::math::Pose3d& tagPose = it->second;
    if (!firstTagPose) {
      firstTagPose = &tagPose;
    }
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

  // A planar target can be seen from two poses that fit its corners about
  // equally well. SQPnP only returns one of them, which may be the wrong one,
  // so planar targets are solved with IPPE, which returns both and lets the
  // ambiguity reflect them.
  //
  // IPPE needs the corners in a frame where the target's plane is Z = 0, so
  // solve in the first tag's square frame (recentered if there are several
  // tags) and map the result into the tag poses' frame afterwards. The square
  // frame's X, Y and Z axes are the tag frame's Y, -Z and -X: see cornerOffsets
  // above.
  Eigen::Matrix3d tagFromSquare;
  tagFromSquare << 0, 0, -1,  //
      1, 0, 0,                //
      0, -1, 0;
  const wpi::math::Transform3d tagToSquare{
      wpi::math::Translation3d{}, wpi::math::Rotation3d{tagFromSquare}};
  const wpi::math::Transform3d originToTag{firstTagPose->Translation(),
                                           firstTagPose->Rotation()};
  const wpi::math::Transform3d squareToOrigin =
      tagToSquare.Inverse() + originToTag.Inverse();
  wpi::math::Transform3d solveFrameToOrigin;
  cv::SolvePnPMethod method = cv::SOLVEPNP_SQPNP;
  if (objectPoints.size() == 4) {
    // IPPE_SQUARE needs the corners in exactly this layout
    double hm = h.value();
    objectPoints = {{-hm, hm, 0}, {hm, hm, 0}, {hm, -hm, 0}, {-hm, -hm, 0}};
    solveFrameToOrigin = squareToOrigin;
    method = cv::SOLVEPNP_IPPE_SQUARE;
  } else {
    std::vector<cv::Point3d> planePoints;
    planePoints.reserve(objectPoints.size());
    for (const cv::Point3d& point : objectPoints) {
      wpi::math::Translation3d p =
          wpi::math::Translation3d{wpi::units::meter_t{point.x},
                                   wpi::units::meter_t{point.y},
                                   wpi::units::meter_t{point.z}}
              .RotateBy(squareToOrigin.Rotation()) +
          squareToOrigin.Translation();
      // Written so that a NaN coordinate counts as out of plane
      if (!(std::abs(p.Z().value()) <= kCoplanarTolerance)) {
        break;
      }
      planePoints.emplace_back(p.X().value(), p.Y().value(), 0);
    }
    if (planePoints.size() == objectPoints.size()) {
      // Center the frame on the tags: refining converges poorly when the frame
      // it rotates about is off to one side
      cv::Point3d center;
      for (const cv::Point3d& point : planePoints) {
        center += point;
      }
      center /= static_cast<double>(planePoints.size());
      for (cv::Point3d& point : planePoints) {
        point -= center;
      }
      objectPoints = std::move(planePoints);
      solveFrameToOrigin = wpi::math::Transform3d{
          squareToOrigin.Translation() -
              wpi::math::Translation3d{wpi::units::meter_t{center.x},
                                       wpi::units::meter_t{center.y}, 0_m},
          squareToOrigin.Rotation()};
      method = cv::SOLVEPNP_IPPE;
    }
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
        false, method, cv::noArray(), cv::noArray(), reprojectionError);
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
  std::vector<Candidate> candidates;
  for (int i = 0; i < solutions; ++i) {
    double error = static_cast<size_t>(i) < errors.size() ? errors[i] : 0;
    if (!std::isfinite(error) || !cv::checkRange(rvecs[i]) ||
        !cv::checkRange(tvecs[i])) {
      continue;
    }
    // IPPE doesn't minimize reprojection error, which makes it much less
    // accurate than SQPnP when looking nearly straight at several tags
    if (method == cv::SOLVEPNP_IPPE) {
      RefinePose(objectPoints, imagePoints, cameraMatrix, rvecs[i], tvecs[i],
                 error);
    }
    // The solve only sees the tags' local frame, so a tag pose that isn't
    // finite doesn't show up until the solution is mapped into the tag poses'
    // frame
    wpi::math::Transform3d pose =
        TransformFromPnP(rvecs[i], tvecs[i]) + solveFrameToOrigin;
    if (!IsFinite(pose)) {
      continue;
    }
    candidates.push_back({pose, error});
  }
  std::stable_sort(
      candidates.begin(), candidates.end(),
      [](const Candidate& a, const Candidate& b) { return a.error < b.error; });

  if (candidates.empty()) {
    return FailedEstimate();
  }
  // Refining can bring both IPPE poses to the same solution, in which case the
  // pose isn't ambiguous
  if (method == cv::SOLVEPNP_IPPE && candidates.size() == 2) {
    double angle = std::abs(candidates[0]
                                .pose.Rotation()
                                .RelativeTo(candidates[1].pose.Rotation())
                                .Angle()
                                .value());
    // The angle can come out near 2π instead of 0
    if (std::min(angle, 2 * std::numbers::pi - angle) <
        kSamePoseTolerance.value()) {
      candidates.pop_back();
    }
  }
  if (candidates.size() < 2) {
    return {candidates[0].pose, wpi::math::Transform3d{}, candidates[0].error,
            std::numeric_limits<double>::infinity()};
  }
  return {candidates[0].pose, candidates[1].pose, candidates[0].error,
          candidates[1].error};
}
