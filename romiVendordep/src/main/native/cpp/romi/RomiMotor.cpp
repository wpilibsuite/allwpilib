// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/romi/RomiMotor.hpp"

#include <format>
#include <string>

#include "wpi/romi/OnBoardIO.hpp"

using namespace wpi::romi;

RomiMotor::RomiMotor(int channel) {
  OnBoardIO::AllocatePWM(channel);

  m_deviceName = std::format("PWM:{}", channel);
  m_simDevice = hal::SimDevice(m_deviceName.c_str());

  if (m_simDevice) {
    m_simDevice.CreateBoolean("init", hal::SimDevice::Direction::OUTPUT, true);
    m_simSpeed = m_simDevice.CreateDouble(
        "speed", hal::SimDevice::Direction::OUTPUT, 0.0);
  }
}

RomiMotor::~RomiMotor() {
  UnregisterMotorSafety();
}

void RomiMotor::SetThrottle(double throttle) {
  if (m_simSpeed) {
    m_simSpeed.Set(m_inverted ? -throttle : throttle);
  }

  for (auto& follower : m_nonowningFollowers) {
    follower->SetThrottle(throttle);
  }
  for (auto& follower : m_owningFollowers) {
    follower->SetThrottle(throttle);
  }
}

double RomiMotor::GetThrottle() const {
  if (m_simSpeed) {
    return m_simSpeed.Get();
  }

  return 0.0;
}

void RomiMotor::SetInverted(bool isInverted) {
  m_inverted = isInverted;
}

bool RomiMotor::GetInverted() const {
  return m_inverted;
}

void RomiMotor::StopMotor() {
  SetThrottle(0.0);
}

void RomiMotor::AddFollower(RomiMotor& follower) {
  m_nonowningFollowers.emplace_back(&follower);
}

std::string RomiMotor::GetDescription() const {
  return m_deviceName;
}
