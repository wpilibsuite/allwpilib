// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "wpi/hal/SimDevice.hpp"
#include "wpi/hardware/motor/MotorController.hpp"
#include "wpi/hardware/motor/MotorSafety.hpp"

namespace wpi::xrp {

/**
 * @defgroup xrp_api XRP Hardware API
 * @{
 */

/**
 * XRPMotor.
 *
 * <p>A SimDevice based motor controller representing the motors on an XRP robot
 *
 * This class is provided by the XRP VendorDep
 */
class XRPMotor : public wpi::MotorController, public wpi::MotorSafety {
 public:
  /**
   * Constructs an XRPMotor.
   *
   * @param deviceNum the motor channel
   */
  explicit XRPMotor(int deviceNum);
  ~XRPMotor() override;

  XRPMotor(XRPMotor&&) = default;
  XRPMotor& operator=(XRPMotor&&) = default;

  void SetThrottle(double throttle) override;
  double GetThrottle() const override;

  void SetInverted(bool isInverted) override;
  bool GetInverted() const override;

 protected:
  void StopMotor() override;
  std::string GetDescription() const override;

  /**
   * Make the given XRP motor follow the output of this one.
   *
   * @param follower The motor follower.
   */
  void AddFollower(XRPMotor& follower);

  /**
   * Make the given XRP motor follow the output of this one.
   *
   * @param follower The motor follower.
   */
  template <std::derived_from<XRPMotor> T>
  void AddFollower(T&& follower) {
    m_owningFollowers.emplace_back(
        std::make_unique<std::decay_t<T>>(std::forward<T>(follower)));
  }

 private:
  hal::SimDevice m_simDevice;
  hal::SimDouble m_simThrottle;
  hal::SimBoolean m_simInverted;

  std::string m_deviceName;

  std::vector<XRPMotor*> m_nonowningFollowers;
  std::vector<std::unique_ptr<XRPMotor>> m_owningFollowers;

  static std::map<int, std::string> s_simDeviceMap;
  static std::set<int> s_registeredDevices;

  static void CheckDeviceAllocation(int deviceNum);
};

/** @} */

}  // namespace wpi::xrp
