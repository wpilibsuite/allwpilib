// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string>
#include <utility>
#include <vector>

#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/trajectory/HolonomicSample.hpp"
#include "wpi/math/trajectory/Trajectory.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/UsageReporting.hpp"

namespace wpi::math {

/**
 * A trajectory for holonomic (omni-directional) drive robots.
 *
 * Uses constant-acceleration kinematic interpolation between samples.
 */
class WPILIB_DLLEXPORT HolonomicTrajectory
    : public Trajectory<HolonomicSample> {
 public:
  /**
   * Constructs a HolonomicTrajectory from a vector of samples.
   *
   * @param samples The samples of the trajectory. Order does not matter as
   *                they will be sorted internally.
   * @throws std::invalid_argument if the vector of samples is empty.
   */
  explicit HolonomicTrajectory(std::vector<HolonomicSample> samples)
      : Trajectory<HolonomicSample>(std::move(samples)) {
    ++instances;
    wpi::util::ReportUsage("HolonomicTrajectory", std::to_string(instances));
  }

  /**
   * Interpolates between two samples using kinematic interpolation.
   *
   * @param start The starting sample.
   * @param end The ending sample.
   * @param t The interpolation parameter between 0 and 1.
   * @return The interpolated sample.
   */
  HolonomicSample Interpolate(const HolonomicSample& start,
                              const HolonomicSample& end, double t) const final;

  /**
   * Transforms all poses in the trajectory by the given transform.
   *
   * @param transform The transform to apply to the poses.
   * @return The transformed trajectory.
   */
  HolonomicTrajectory TransformBy(const Transform2d& transform) const;

  /**
   * Transforms all poses so they are relative to the given pose.
   *
   * @param pose The pose to make the trajectory relative to.
   * @return The transformed trajectory.
   */
  HolonomicTrajectory RelativeTo(const Pose2d& pose) const;

  /**
   * Concatenates another trajectory to this trajectory.
   *
   * @param other The trajectory to concatenate.
   * @return The concatenated trajectory.
   */
  HolonomicTrajectory Concatenate(const HolonomicTrajectory& other) const;

  /**
   * Concatenates another trajectory to this trajectory.
   *
   * @param other The trajectory to concatenate.
   * @return The concatenated trajectory.
   */
  HolonomicTrajectory operator+(const HolonomicTrajectory& other) const {
    return Concatenate(other);
  }

 private:
  inline static int instances = 0;
};

WPILIB_DLLEXPORT
void to_json(wpi::util::json& json, const HolonomicTrajectory& trajectory);

}  // namespace wpi::math

namespace wpi::util {

class json;

template <typename T>
struct json_serializer;

/**
 * Deserializes a HolonomicTrajectory from JSON.
 *
 * @throws std::invalid_argument if the trajectory has no samples or doesn't
 *         start at time zero.
 */
template <>
struct WPILIB_DLLEXPORT json_serializer<wpi::math::HolonomicTrajectory> {
  static wpi::math::HolonomicTrajectory from(const json& json);
};

}  // namespace wpi::util

#include "wpi/math/trajectory/proto/HolonomicTrajectoryProto.hpp"
