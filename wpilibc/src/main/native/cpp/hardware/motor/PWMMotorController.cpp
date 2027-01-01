// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hardware/motor/PWMMotorController.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "wpi/system/Errors.hpp"
#include "wpi/system/RobotController.hpp"
#include "wpi/telemetry/TelemetryTable.hpp"

using namespace wpi;

void PWMMotorController::SetThrottle(double throttle) {
  if (m_isInverted) {
    throttle = -throttle;
  }
  SetDutyCycleInternal(throttle);
  for (auto& follower : m_followers) {
    follower->SetThrottle(throttle);
  }

  Feed();
}

double PWMMotorController::GetThrottle() const {
  return GetDutyCycleInternal() * (m_isInverted ? -1.0 : 1.0);
}

wpi::units::volt_t PWMMotorController::GetVoltage() const {
  return GetThrottle() * RobotController::GetBatteryVoltage();
}

void PWMMotorController::SetInverted(bool isInverted) {
  m_isInverted = isInverted;
}

bool PWMMotorController::GetInverted() const {
  return m_isInverted;
}

void PWMMotorController::StopMotor() {
  m_pwm.SetDisabled();

  if (m_simThrottle) {
    m_simThrottle.Set(0.0);
  }

  for (auto& follower : m_followers) {
    follower->StopMotor();
  }
}

std::string PWMMotorController::GetDescription() const {
  return std::format("PWM {}", GetChannel());
}

int PWMMotorController::GetChannel() const {
  return m_pwm.GetChannel();
}

void PWMMotorController::EnableDeadbandElimination(bool eliminateDeadband) {
  m_eliminateDeadband = eliminateDeadband;
}

std::string GetFollowerStringCycle(std::vector<int>& visitedChannels) {
  std::string result;
  bool first = true;
  for (auto current : visitedChannels) {
    if (first) {
      result = std::format("{}", current);
      first = false;
      continue;
    }
    result += std::format(" -> {}", current);
  }
  return result;
}

void PWMMotorController::ValidateFollowerConfiguration(
    std::vector<int>& visitedChannels) {
  if (m_leader) {
    if (std::find(visitedChannels.begin(), visitedChannels.end(),
                  m_leader->GetChannel()) == visitedChannels.end()) {
      visitedChannels.push_back(m_leader->GetChannel());
    } else {
      throw WPILIB_MakeError(err::ParameterOutOfRange,
                             "Follower cycle detected: {}",
                             GetFollowerStringCycle(visitedChannels));
    }
    m_leader->ValidateFollowerConfiguration(visitedChannels);
  }
}

void PWMMotorController::Follow(PWMMotorController& leader) & {
  if (GetChannel() == leader.GetChannel()) {
    throw WPILIB_MakeError(err::InvalidParameter, "Cannot follow self");
  }
  if (m_leader == &leader) {
    return;
  }
  std::vector<int> channels{GetChannel(), leader.GetChannel()};
  leader.ValidateFollowerConfiguration(channels);
  Unfollow();
  leader.m_followers.push_back(this);
  m_leader = &leader;
}

void PWMMotorController::Unfollow() {
  if (m_leader) {
    std::erase(m_leader->m_followers, this);
    m_leader = nullptr;
    SetThrottle(0);
  }
}

PWMMotorController::~PWMMotorController() {
  UnregisterMotorSafety();
  Unfollow();
  for (auto follower : m_followers) {
    follower->m_leader = nullptr;
    follower->SetThrottle(0);
  }
}

PWMMotorController::PWMMotorController(int channel) : m_pwm{channel} {
  m_simDevice = wpi::hal::SimDevice{"PWMMotorController", channel};
  if (m_simDevice) {
    m_simThrottle = m_simDevice.CreateDouble(
        "Throttle", wpi::hal::SimDevice::Direction::OUTPUT, 0.0);
    m_pwm.SetSimDevice(m_simDevice);
  }
}

PWMMotorController::PWMMotorController(PWMMotorController&& rhs)
    : MotorSafety{std::move(rhs)},
      m_pwm{std::move(rhs.m_pwm)},
      m_isInverted{rhs.m_isInverted},
      m_eliminateDeadband{rhs.m_eliminateDeadband},
      m_minPwm{rhs.m_minPwm},
      m_deadbandMinPwm{rhs.m_deadbandMinPwm},
      m_centerPwm{rhs.m_centerPwm},
      m_deadbandMaxPwm{rhs.m_deadbandMaxPwm},
      m_maxPwm{rhs.m_maxPwm} {
  std::swap(m_simDevice, rhs.m_simDevice);
  std::swap(m_simThrottle, rhs.m_simThrottle);

  // Take rhs's place among its leader and followers
  m_followers = std::move(rhs.m_followers);
  rhs.m_followers.clear();
  for (auto follower : m_followers) {
    follower->m_leader = this;
  }

  if (rhs.m_leader) {
    std::ranges::replace(rhs.m_leader->m_followers, &rhs, this);
    m_leader = std::exchange(rhs.m_leader, nullptr);
  }
}

PWMMotorController& PWMMotorController::operator=(PWMMotorController&& rhs) {
  if (this == &rhs) {
    return *this;
  }

  // Detach from this object's old leader and followers
  Unfollow();
  for (auto follower : m_followers) {
    follower->m_leader = nullptr;
    follower->SetThrottle(0);
  }
  m_followers.clear();

  MotorSafety::operator=(std::move(rhs));
  std::exchange(m_pwm, std::move(rhs.m_pwm));
  m_isInverted = rhs.m_isInverted;
  std::exchange(m_simDevice, std::move(rhs.m_simDevice));
  std::exchange(m_simThrottle, std::move(rhs.m_simThrottle));

  m_eliminateDeadband = rhs.m_eliminateDeadband;
  m_minPwm = rhs.m_minPwm;
  m_deadbandMinPwm = rhs.m_deadbandMinPwm;
  m_centerPwm = rhs.m_centerPwm;
  m_deadbandMaxPwm = rhs.m_deadbandMaxPwm;
  m_maxPwm = rhs.m_maxPwm;

  // Take rhs's place among its leader and followers
  m_followers = std::move(rhs.m_followers);
  rhs.m_followers.clear();
  for (auto follower : m_followers) {
    follower->m_leader = this;
  }

  if (rhs.m_leader) {
    std::ranges::replace(rhs.m_leader->m_followers, &rhs, this);
    m_leader = std::exchange(rhs.m_leader, nullptr);
  }

  return *this;
}

void PWMMotorController::LogTo(wpi::telemetry::TelemetryTable& table) const {
  table.Log("Value", GetThrottle());
}

std::string_view PWMMotorController::GetTelemetryType() const {
  return "Motor Controller";
}

wpi::units::microsecond_t PWMMotorController::GetMinPositivePwm() const {
  if (m_eliminateDeadband) {
    return m_deadbandMaxPwm;
  } else {
    return m_centerPwm + 1_us;
  }
}

wpi::units::microsecond_t PWMMotorController::GetMaxNegativePwm() const {
  if (m_eliminateDeadband) {
    return m_deadbandMinPwm;
  } else {
    return m_centerPwm - 1_us;
  }
}

wpi::units::microsecond_t PWMMotorController::GetPositiveScaleFactor() const {
  return m_maxPwm - GetMinPositivePwm();
}

wpi::units::microsecond_t PWMMotorController::GetNegativeScaleFactor() const {
  return GetMaxNegativePwm() - m_minPwm;
}

void PWMMotorController::SetDutyCycleInternal(double dutyCycle) {
  if (std::isfinite(dutyCycle)) {
    dutyCycle = std::clamp(dutyCycle, -1.0, 1.0);
  } else {
    dutyCycle = 0.0;
  }

  if (m_simThrottle) {
    m_simThrottle.Set(dutyCycle);
  }

  wpi::units::microsecond_t rawValue;
  if (dutyCycle == 0.0) {
    rawValue = m_centerPwm;
  } else if (dutyCycle > 0.0) {
    rawValue = wpi::units::microsecond_t{static_cast<double>(std::lround(
                   (dutyCycle * GetPositiveScaleFactor()).value()))} +
               GetMinPositivePwm();
  } else {
    rawValue = wpi::units::microsecond_t{static_cast<double>(std::lround(
                   (dutyCycle * GetNegativeScaleFactor()).value()))} +
               GetMaxNegativePwm();
  }

  m_pwm.SetPulseTime(rawValue);
}

double PWMMotorController::GetDutyCycleInternal() const {
  wpi::units::microsecond_t rawValue = m_pwm.GetPulseTime();

  if (rawValue == 0_us) {
    return 0.0;
  } else if (rawValue > m_maxPwm) {
    return 1.0;
  } else if (rawValue < m_minPwm) {
    return -1.0;
  } else if (rawValue > GetMinPositivePwm()) {
    return ((rawValue - GetMinPositivePwm()) / GetPositiveScaleFactor())
        .value();
  } else if (rawValue < GetMaxNegativePwm()) {
    return ((rawValue - GetMaxNegativePwm()) / GetNegativeScaleFactor())
        .value();
  } else {
    return 0.0;
  }
}

void PWMMotorController::SetBounds(wpi::units::microsecond_t maxPwm,
                                   wpi::units::microsecond_t deadbandMaxPwm,
                                   wpi::units::microsecond_t centerPwm,
                                   wpi::units::microsecond_t deadbandMinPwm,
                                   wpi::units::microsecond_t minPwm) {
  m_maxPwm = maxPwm;
  m_deadbandMaxPwm = deadbandMaxPwm;
  m_centerPwm = centerPwm;
  m_deadbandMinPwm = deadbandMinPwm;
  m_minPwm = minPwm;
}
