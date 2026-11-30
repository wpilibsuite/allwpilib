// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <array>

#include "wpi/math/system/DCMotor.hpp"
#include "wpi/math/system/LinearSystem.hpp"
#include "wpi/simulation/LinearSystemSim.hpp"
#include "wpi/units/angle.hpp"
#include "wpi/units/angular_acceleration.hpp"
#include "wpi/units/angular_velocity.hpp"
#include "wpi/units/current.hpp"
#include "wpi/units/moment_of_inertia.hpp"
#include "wpi/units/torque.hpp"
#include "wpi/units/voltage.hpp"

namespace wpi::sim {
/**
 * Represents a simulated DC motor mechanism.
 */
class DCMotorSim : public LinearSystemSim<2, 1, 2> {
 public:
  /**
   * Creates a simulated DC motor mechanism.
   *
   * @param plant The linear system representing the DC motor. This system can
   *     be created with
   *     wpi::math::Models::AngularPositionFromPhysicalConstants() or
   *     wpi::math::Models::AngularPositionFromSysId().
   * @param gearbox The type of and number of motors in the DC motor gearbox.
   * @param measurementStdDevs The standard deviation of the measurement noise.
   */
  DCMotorSim(const wpi::math::LinearSystem<2, 1, 2>& plant,
             const wpi::math::DCMotor& gearbox,
             const std::array<double, 2>& measurementStdDevs = {0.0, 0.0});

  using LinearSystemSim::SetState;

  /**
   * Sets the state of the DC motor.
   *
   * @param angularPosition The new position
   * @param angularVelocity The new velocity
   */
  void SetState(wpi::units::radian_t angularPosition,
                wpi::units::radians_per_second_t angularVelocity);

  /**
   * Sets the DC motor's angular position.
   *
   * @param angularPosition The new position in radians.
   */
  void SetAngle(wpi::units::radian_t angularPosition);

  /**
   * Sets the DC motor's angular velocity.
   *
   * @param angularVelocity The new velocity in radians per second.
   */
  void SetAngularVelocity(wpi::units::radians_per_second_t angularVelocity);

  /**
   * Returns the DC motor position.
   *
   * @return The DC motor position.
   */
  wpi::units::radian_t GetAngularPosition() const;

  /**
   * Returns the DC motor velocity.
   *
   * @return The DC motor velocity.
   */
  wpi::units::radians_per_second_t GetAngularVelocity() const;

  /**
   * Returns the DC motor acceleration.
   *
   * @return The DC motor acceleration
   */
  wpi::units::radians_per_second_squared_t GetAngularAcceleration() const;

  /**
   * Returns the DC motor torque.
   *
   * @return The DC motor torque
   */
  wpi::units::newton_meter_t GetTorque() const;

  /**
   * Returns the current drawn by the DC motor from its motor controller. A
   * positive value corresponds to torque output in the positive (forward)
   * direction, while a negative value corresponds to torque output in the
   * negative (reverse) direction.
   *
   * @return The DC motor current draw.
   */
  wpi::units::ampere_t GetMotorCurrent() const;

  /**
   * Returns the current drawn by the DC motor controller from the battery. A
   * positive value corresponds to current being drawn from the battery, while
   * a negative value corresponds to current being regenerated into the
   * battery.
   *
   * @return The DC motor controller current draw.
   */
  wpi::units::ampere_t GetSupplyCurrent() const;

  /**
   * Gets the input voltage for the DC motor.
   *
   * @return The DC motor input voltage.
   */
  wpi::units::volt_t GetInputVoltage() const;

  /**
   * Sets the input voltage for the DC motor.
   *
   * @param voltage The input voltage.
   */
  void SetInputVoltage(wpi::units::volt_t voltage);

  /**
   * Returns the gearbox.
   */
  const wpi::math::DCMotor& GetGearbox() const;

  /**
   * Returns the gearing;
   */
  double GetGearing() const;

  /**
   * Returns the moment of inertia
   */
  wpi::units::kilogram_square_meter_t GetJ() const;

 private:
  wpi::math::DCMotor m_gearbox;
  double m_gearing;
  wpi::units::kilogram_square_meter_t m_j;
};
}  // namespace wpi::sim
