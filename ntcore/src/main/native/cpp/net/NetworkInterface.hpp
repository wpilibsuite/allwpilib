// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "MessageHandler.hpp"

namespace wpi::tsp {
struct ClockModel;
}  // namespace wpi::tsp

namespace wpi::nt::net {

class ILocalStorage : public ServerMessageHandler {
 public:
  virtual void StartNetwork(ClientMessageHandler* network) = 0;
  /**
   * Applies an accepted UDP clock estimate to the remote value cache.
   *
   * @param model New mapping from local to server time.
   * @param previous Pre-outage clock on reacquisition, otherwise nullptr.
   */
  virtual void UpdateRemoteClock(const tsp::ClockModel& model,
                                 const tsp::ClockModel* previous) = 0;
  virtual void ClearNetwork() = 0;
};

}  // namespace wpi::nt::net
