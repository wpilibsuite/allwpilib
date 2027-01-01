// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>
#include <string>

#include <Eigen/Core>

#include "wpi/math/controller/DifferentialDriveWheelVoltages.hpp"
#include "wpi/math/fmt/Eigen.hpp"
#include "wpi/math/geometry/Pose2d.hpp"
#include "wpi/math/system/LinearSystem.hpp"
#include "wpi/math/trajectory/DifferentialSample.hpp"
#include "wpi/math/util/MathShared.hpp"
#include "wpi/math/util/StateSpaceUtil.hpp"
#include "wpi/units/length.hpp"
#include "wpi/units/time.hpp"
#include "wpi/units/velocity.hpp"
#include "wpi/util/SymbolExports.hpp"
#include "wpi/util/UsageReporting.hpp"
#include "wpi/util/array.hpp"

namespace wpi::math {

/**
 * The linear time-varying differential drive controller has a similar form to
 * the LQR, but the model used to compute the controller gain is the nonlinear
 * differential drive model linearized around the drivetrain's current state. We
 * precompute gains for important places in our state-space, then interpolate
 * between them with a lookup table to save computational resources.
 *
 * This controller has a flat hierarchy with pose and wheel velocity references
 * and voltage outputs. This is different from a unicycle controller's nested
 * hierarchy where the top-level controller has a pose reference and chassis
 * velocity command outputs, and the low-level controller has wheel velocity
 * references and voltage outputs. Flat hierarchies are easier to tune in one
 * shot.
 */
class WPILIB_DLLEXPORT LTVDifferentialDriveController {
 public:
  /**
   * Constructs a linear time-varying differential drive controller.
   *
   * See
   * https://docs.wpilib.org/en/stable/docs/software/advanced-controls/state-space/state-space-intro.html#lqr-tuning
   * for how to select the tolerances.
   *
   * @param plant      The differential drive velocity plant.
   * @param trackwidth The distance between the differential drive's left and
   *                   right wheels.
   * @param Qelems     The maximum desired error tolerance for each state.
   * @param Relems     The maximum desired control effort for each input.
   * @param dt         Discretization timestep.
   * @throws std::invalid_argument If a tolerance is zero, or a control effort
   *     tolerance is infinite.
   */
  LTVDifferentialDriveController(const wpi::math::LinearSystem<2, 2, 2>& plant,
                                 wpi::units::meter_t trackwidth,
                                 const wpi::util::array<double, 5>& Qelems,
                                 const wpi::util::array<double, 2>& Relems,
                                 wpi::units::second_t dt)
      : m_trackwidth{trackwidth},
        m_A{plant.A()},
        m_B{plant.B()},
        m_Q{wpi::math::CostMatrix(Qelems)},
        m_R{wpi::math::CostMatrix(Relems)},
        m_dt{dt} {
    if (!m_Q.allFinite()) {
      std::string msg = std::format("Q must be finite.\n\nQ =\n{}\n", m_Q);

      wpi::math::MathSharedStore::ReportError(msg);
      throw std::invalid_argument(msg);
    }

    if (!m_R.allFinite() || (m_R.diagonal().array() == 0.0).any()) {
      std::string msg = std::format(
          "R must be finite and positive definite.\n\nR =\n{}\n", m_R);

      wpi::math::MathSharedStore::ReportError(msg);
      throw std::invalid_argument(msg);
    }

    ++instances;
    wpi::util::ReportUsage("LTVDifferentialDriveController",
                           std::to_string(instances));
  }

  /**
   * Move constructor.
   */
  LTVDifferentialDriveController(LTVDifferentialDriveController&&) = default;

  /**
   * Move assignment operator.
   */
  LTVDifferentialDriveController& operator=(LTVDifferentialDriveController&&) =
      default;

  /**
   * Returns true if the pose error is within tolerance of the reference.
   */
  bool AtReference() const {
    return std::abs(m_error(0)) < m_tolerance(0) &&
           std::abs(m_error(1)) < m_tolerance(1) &&
           std::abs(m_error(2)) < m_tolerance(2) &&
           std::abs(m_error(3)) < m_tolerance(3) &&
           std::abs(m_error(4)) < m_tolerance(4);
  }

  /**
   * Sets the pose error which is considered tolerable for use with
   * AtReference().
   *
   * The default tolerance is (x = 0.05 m, y = 0.05 m, heading = 0.05 rad,
   * left velocity = ∞, right velocity = ∞).
   *
   * @param poseTolerance Pose error which is tolerable.
   * @param leftVelocityTolerance Left velocity error which is tolerable.
   * @param rightVelocityTolerance Right velocity error which is tolerable.
   */
  void SetTolerance(const Pose2d& poseTolerance,
                    wpi::units::meters_per_second_t leftVelocityTolerance,
                    wpi::units::meters_per_second_t rightVelocityTolerance) {
    m_tolerance = Eigen::Vector<double, 5>{
        poseTolerance.X().value(), poseTolerance.Y().value(),
        poseTolerance.Rotation().Radians().value(),
        leftVelocityTolerance.value(), rightVelocityTolerance.value()};
  }

  /**
   * Returns the left and right output voltages of the LTV controller.
   *
   * The reference pose, linear velocity, and angular velocity should come from
   * a drivetrain trajectory.
   *
   * @param currentPose      The current pose.
   * @param leftVelocity     The current left velocity.
   * @param rightVelocity    The current right velocity.
   * @param poseRef          The desired pose.
   * @param leftVelocityRef  The desired left velocity.
   * @param rightVelocityRef The desired right velocity.
   */
  DifferentialDriveWheelVoltages Calculate(
      const Pose2d& currentPose, wpi::units::meters_per_second_t leftVelocity,
      wpi::units::meters_per_second_t rightVelocity, const Pose2d& poseRef,
      wpi::units::meters_per_second_t leftVelocityRef,
      wpi::units::meters_per_second_t rightVelocityRef);

  /**
   * Returns the left and right output voltages of the LTV controller.
   *
   * The reference pose, linear velocity, and angular velocity should come from
   * a drivetrain trajectory.
   *
   * @param currentPose  The current pose.
   * @param leftVelocity The left velocity.
   * @param rightVelocity The right velocity.
   * @param desiredState The desired pose, linear velocity, and angular velocity
   *                     from a trajectory.
   */
  DifferentialDriveWheelVoltages Calculate(
      const Pose2d& currentPose, wpi::units::meters_per_second_t leftVelocity,
      wpi::units::meters_per_second_t rightVelocity,
      const DifferentialSample& desiredState) {
    return Calculate(currentPose, leftVelocity, rightVelocity,
                     desiredState.pose, desiredState.leftVelocity,
                     desiredState.rightVelocity);
  }

 private:
  inline static int instances = 0;

  wpi::units::meter_t m_trackwidth;

  // Continuous velocity dynamics
  Eigen::Matrix<double, 2, 2> m_A;
  Eigen::Matrix<double, 2, 2> m_B;

  // LQR cost matrices
  Eigen::Matrix<double, 5, 5> m_Q;
  Eigen::Matrix<double, 2, 2> m_R;

  wpi::units::second_t m_dt;

  Eigen::Vector<double, 5> m_error = Eigen::Vector<double, 5>::Zero();
  Eigen::Vector<double, 5> m_tolerance{0.05, 0.05, 0.05,
                                       std::numeric_limits<double>::infinity(),
                                       std::numeric_limits<double>::infinity()};
};

}  // namespace wpi::math
