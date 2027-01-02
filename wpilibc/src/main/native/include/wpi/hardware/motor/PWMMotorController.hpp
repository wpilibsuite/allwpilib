// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>
#include <string>
#include <vector>

#include "wpi/hal/SimDevice.hpp"
#include "wpi/hardware/discrete/PWM.hpp"
#include "wpi/hardware/motor/MotorController.hpp"
#include "wpi/hardware/motor/MotorSafety.hpp"
#include "wpi/telemetry/TelemetryLoggable.hpp"
#include "wpi/units/voltage.hpp"

namespace wpi {

/**
 * Common base class for all PWM Motor Controllers.
 */
class PWMMotorController : public MotorController,
                           public MotorSafety,
                           public wpi::telemetry::TelemetryLoggable {
 public:
  ~PWMMotorController() override;

  PWMMotorController(PWMMotorController&& rhs);
  PWMMotorController& operator=(PWMMotorController&& rhs);

  void SetThrottle(double throttle) override;

  double GetThrottle() const override;

  /**
   * Gets the voltage output of the motor controller, nominally between -12 V
   * and 12 V.
   *
   * @return The voltage of the motor controller, nominally between -12 V and 12
   *     V.
   */
  virtual wpi::units::volt_t GetVoltage() const;

  void SetInverted(bool isInverted) override;

  bool GetInverted() const override;

  int GetChannel() const;

  /**
   * Optionally eliminate the deadband from a motor controller.
   *
   * @param eliminateDeadband If true, set the motor curve on the motor
   *                          controller to eliminate the deadband in the middle
   *                          of the range. Otherwise, keep the full range
   *                          without modifying any values.
   */
  void EnableDeadbandElimination(bool eliminateDeadband);

  /**
   * Make this PWM motor controller follow the output of the given one.
   *
   * If this motor controller is already following another one, it stops
   * following that one first.
   *
   * @param leader The motor controller to follow.
   */
  void Follow(PWMMotorController& leader) &;

  /**
   * Stop following the current leader and stops the motor. Does nothing if this
   * motor controller isn't following another one.
   */
  void Unfollow();

  void LogTo(wpi::telemetry::TelemetryTable& table) const override;

  std::string_view GetTelemetryType() const override;

 protected:
  // MotorSafety interface
  void StopMotor() override;
  std::string GetDescription() const override;

  /**
   * Constructor for a PWM Motor Controller connected via PWM.
   *
   * @param channel The SmartIO channel that the controller is attached to.
   */
  explicit PWMMotorController(int channel);

  /// PWM instances for motor controller.
  PWM m_pwm;

  void SetDutyCycleInternal(double dutyCycle);
  double GetDutyCycleInternal() const;

  void SetBounds(wpi::units::microsecond_t maxPwm,
                 wpi::units::microsecond_t deadbandMaxPwm,
                 wpi::units::microsecond_t centerPwm,
                 wpi::units::microsecond_t deadbandMinPwm,
                 wpi::units::microsecond_t minPwm);

 private:
  PWMMotorController* m_leader = nullptr;
  bool m_isInverted = false;
  std::vector<PWMMotorController*> m_followers;

  wpi::hal::SimDevice m_simDevice;
  wpi::hal::SimDouble m_simThrottle;

  bool m_eliminateDeadband{0};
  wpi::units::microsecond_t m_minPwm{0};
  wpi::units::microsecond_t m_deadbandMinPwm{0};
  wpi::units::microsecond_t m_centerPwm{0};
  wpi::units::microsecond_t m_deadbandMaxPwm{0};
  wpi::units::microsecond_t m_maxPwm{0};

  wpi::units::microsecond_t GetMinPositivePwm() const;
  wpi::units::microsecond_t GetMaxNegativePwm() const;
  wpi::units::microsecond_t GetPositiveScaleFactor() const;
  wpi::units::microsecond_t GetNegativeScaleFactor() const;

  PWM* GetPwm() { return &m_pwm; }

  void ValidateFollowerConfiguration(std::vector<int>& visitedChannels);
};

}  // namespace wpi
