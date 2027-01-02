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
#include <Eigen/Eigenvalues>
#include <opencv2/calib3d.hpp>

#include "wpi/apriltag/AprilTagDetection.hpp"
#include "wpi/math/geometry/Quaternion.hpp"
#include "wpi/math/geometry/Rotation3d.hpp"
#include "wpi/math/geometry/Transform3d.hpp"
#include "wpi/math/geometry/Translation3d.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/length.hpp"

using namespace wpi::apriltag;

// Refined poses whose rotations differ by less than this are the same solution.
static constexpr wpi::units::radian_t kSamePoseTolerance = 1_deg;

namespace {

// A solution in the frame the corners were solved in
struct Solution {
  cv::Mat rvec;
  cv::Mat tvec;
  double error;
};

struct Candidate {
  wpi::math::Transform3d pose;
  double error;
};

}  // namespace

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

// Runs one of OpenCV's PnP solvers. Returns no solutions if it fails, and
// leaves out any that aren't finite.
static std::vector<Solution> SolvePnP(
    const std::vector<cv::Point3d>& objectPoints,
    const std::vector<cv::Point2d>& imagePoints,
    const cv::Matx33d& cameraMatrix, cv::SolvePnPMethod method) {
  std::vector<cv::Mat> rvecs;
  std::vector<cv::Mat> tvecs;
  cv::Mat reprojectionError;
  int count;
  try {
    count = cv::solvePnPGeneric(
        objectPoints, imagePoints, cameraMatrix, cv::noArray(), rvecs, tvecs,
        false, method, cv::noArray(), cv::noArray(), reprojectionError);
  } catch (const cv::Exception&) {
    // OpenCV rejects degenerate inputs (e.g., coincident image points) by
    // throwing; treat those like any other failed solve.
    return {};
  }

  std::vector<double> errors;
  if (!reprojectionError.empty()) {
    cv::Mat errors64;
    reprojectionError.convertTo(errors64, CV_64F);
    errors.assign(errors64.begin<double>(), errors64.end<double>());
  }

  std::vector<Solution> solutions;
  for (int i = 0; i < count; ++i) {
    double error = static_cast<size_t>(i) < errors.size() ? errors[i] : 0;
    if (std::isfinite(error) && cv::checkRange(rvecs[i]) &&
        cv::checkRange(tvecs[i])) {
      solutions.push_back({rvecs[i], tvecs[i], error});
    }
  }
  return solutions;
}

// Gets the reprojection error of a pose, defined the same way as
// solvePnPGeneric. Returns infinity if the pose puts any point behind the
// camera.
static double ReprojectionError(const std::vector<cv::Point3d>& objectPoints,
                                const std::vector<cv::Point2d>& imagePoints,
                                const cv::Matx33d& cameraMatrix,
                                const cv::Mat& rvec, const cv::Mat& tvec) {
  const wpi::math::Transform3d pose = TransformFromPnP(rvec, tvec);
  const Eigen::Matrix3d rotation = pose.Rotation().ToMatrix();
  for (const cv::Point3d& p : objectPoints) {
    double depth =
        rotation.row(2).dot(Eigen::Vector3d{p.x, p.y, p.z}) + pose.Z().value();
    // Written so that NaN counts as behind the camera
    if (!(depth > 0)) {
      return std::numeric_limits<double>::infinity();
    }
  }
  std::vector<cv::Point2d> projected;
  cv::projectPoints(objectPoints, rvec, tvec, cameraMatrix, cv::noArray(),
                    projected);
  return cv::norm(projected, imagePoints, cv::NORM_L2) /
         std::sqrt(2.0 * projected.size());
}

// Solves for the pose of several tags. Returns every distinct solution found,
// in no particular order.
//
// Planar targets can be seen from two poses that fit their corners about
// equally well, and so can targets that are only nearly planar. SQPnP returns
// one of them, which may be the wrong one, so on its own it can't tell whether
// the pose is ambiguous. How far from planar a target has to be before the
// second pose stops fitting depends on its range and on the corner noise, so
// rather than picking a cutoff, always look for the second pose and let its
// reprojection error say how plausible it is.
//
// IPPE returns both poses but only works on planar targets, so give it the
// corners flattened onto their best-fit plane, then refine what it returns
// against the actual corners. Fitting the plane to all of the corners keeps the
// result from depending on the order of the tags.
static std::vector<Candidate> SolveMultiTag(
    const std::vector<cv::Point3d>& objectPoints,
    const std::vector<cv::Point2d>& imagePoints,
    const cv::Matx33d& cameraMatrix) {
  // A corner that isn't finite can't be fit to a plane
  if (!cv::checkRange(objectPoints)) {
    return {};
  }

  Eigen::Matrix3Xd points{3, objectPoints.size()};
  for (size_t i = 0; i < objectPoints.size(); ++i) {
    points.col(i) << objectPoints[i].x, objectPoints[i].y, objectPoints[i].z;
  }
  const Eigen::Vector3d center = points.rowwise().mean();
  points.colwise() -= center;

  // Eigenvalues are in increasing order, so the first eigenvector is the
  // plane's normal. Make it the Z axis, as IPPE needs.
  const Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eigenSolver{
      points * points.transpose()};
  Eigen::Matrix3d originFromPlane;
  originFromPlane.col(0) = eigenSolver.eigenvectors().col(2);
  originFromPlane.col(1) = eigenSolver.eigenvectors().col(1);
  originFromPlane.col(2) = originFromPlane.col(0).cross(originFromPlane.col(1));
  points = originFromPlane.transpose() * points;

  // Everything is solved in this frame, not just IPPE: refining converges
  // poorly when the frame it rotates about is off to one side
  const wpi::math::Rotation3d originToPlaneRotation{
      Eigen::Matrix3d{originFromPlane.transpose()}};
  const wpi::math::Transform3d planeToOrigin{
      -wpi::math::Translation3d{center}.RotateBy(originToPlaneRotation),
      originToPlaneRotation};

  std::vector<cv::Point3d> planePoints;
  std::vector<cv::Point3d> flattenedPoints;
  planePoints.reserve(objectPoints.size());
  flattenedPoints.reserve(objectPoints.size());
  for (const auto& p : points.colwise()) {
    planePoints.emplace_back(p.x(), p.y(), p.z());
    flattenedPoints.emplace_back(p.x(), p.y(), 0);
  }

  std::vector<Candidate> candidates;
  auto addCandidate = [&](const Solution& solution) {
    candidates.push_back(
        {TransformFromPnP(solution.rvec, solution.tvec) + planeToOrigin,
         solution.error});
  };

  for (const Solution& solution :
       SolvePnP(planePoints, imagePoints, cameraMatrix, cv::SOLVEPNP_SQPNP)) {
    addCandidate(solution);
  }
  for (Solution& solution : SolvePnP(flattenedPoints, imagePoints, cameraMatrix,
                                     cv::SOLVEPNP_IPPE)) {
    try {
      // The error IPPE gives is for the flattened corners
      solution.error = ReprojectionError(planePoints, imagePoints, cameraMatrix,
                                         solution.rvec, solution.tvec);
      cv::Mat rvec = solution.rvec.clone();
      cv::Mat tvec = solution.tvec.clone();
      cv::solvePnPRefineLM(planePoints, imagePoints, cameraMatrix,
                           cv::noArray(), rvec, tvec);
      double error =
          ReprojectionError(planePoints, imagePoints, cameraMatrix, rvec, tvec);
      // False if error is NaN
      if (error < solution.error) {
        solution = {rvec, tvec, error};
      }
    } catch (const cv::Exception&) {
      // Use the solution as it was before refining
    }
    if (std::isfinite(solution.error)) {
      addCandidate(solution);
    }
  }
  return candidates;
}

// Gets whether two poses are the same solution.
static bool IsSamePose(const wpi::math::Transform3d& a,
                       const wpi::math::Transform3d& b) {
  double angle =
      std::abs(a.Rotation().RelativeTo(b.Rotation()).Angle().value());
  // The angle can come out near 2π instead of 0
  return std::min(angle, 2 * std::numbers::pi - angle) <
         kSamePoseTolerance.value();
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

  cv::Matx33d cameraMatrix{config.fx, 0,         config.cx,  //
                           0,         config.fy, config.cy,  //
                           0,         0,         1};

  std::vector<Candidate> candidates;
  if (objectPoints.size() == 4) {
    // IPPE_SQUARE needs the corners in exactly this layout, so solve in the
    // tag's square frame and map the results into the tag poses' frame
    // afterwards. The square frame's X, Y and Z axes are the tag frame's Y, -Z
    // and -X: see cornerOffsets above.
    double hm = h.value();
    objectPoints = {{-hm, hm, 0}, {hm, hm, 0}, {hm, -hm, 0}, {-hm, -hm, 0}};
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
    for (const Solution& solution :
         SolvePnP(objectPoints, imagePoints, cameraMatrix,
                  cv::SOLVEPNP_IPPE_SQUARE)) {
      candidates.push_back(
          {TransformFromPnP(solution.rvec, solution.tvec) + squareToOrigin,
           solution.error});
    }
  } else {
    candidates = SolveMultiTag(objectPoints, imagePoints, cameraMatrix);
  }

  // The single-tag solve only sees the tag's local frame, so a tag pose that
  // isn't finite doesn't show up until the solution is mapped into the tag
  // poses' frame
  std::erase_if(candidates, [](const Candidate& candidate) {
    return !IsFinite(candidate.pose);
  });
  if (candidates.empty()) {
    return FailedEstimate();
  }
  std::stable_sort(
      candidates.begin(), candidates.end(),
      [](const Candidate& a, const Candidate& b) { return a.error < b.error; });

  const Candidate& best = candidates[0];
  auto second = candidates.begin() + 1;
  // The multi-tag solvers usually find some of the same solutions, which
  // doesn't make the pose ambiguous
  if (objectPoints.size() > 4) {
    second = std::find_if(second, candidates.end(), [&](const Candidate& c) {
      return !IsSamePose(best.pose, c.pose);
    });
  }
  if (second == candidates.end()) {
    return {best.pose, wpi::math::Transform3d{}, best.error,
            std::numeric_limits<double>::infinity()};
  }
  return {best.pose, second->pose, best.error, second->error};
}
