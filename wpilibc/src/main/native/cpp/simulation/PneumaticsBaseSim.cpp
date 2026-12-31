// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/simulation/PneumaticsBaseSim.hpp"

#include <memory>

#include "wpi/hal/simulation/CanData.h"
#include "wpi/hardware/pneumatic/PneumaticsModuleType.hpp"
#include "wpi/simulation/CTREPCMSim.hpp"
#include "wpi/simulation/REVPHSim.hpp"
#include "wpi/system/Errors.hpp"

using namespace wpi;
using namespace wpi::sim;

std::shared_ptr<PneumaticsBaseSim> PneumaticsBaseSim::GetForType(
    int module, PneumaticsModuleType type) {
  switch (type) {
    case PneumaticsModuleType::REV_PH:
      return std::make_shared<REVPHSim>(module);

    case PneumaticsModuleType::CTRE_PCM:
      return std::make_shared<CTREPCMSim>(module);

    default:
      throw WPILIB_MakeError(err::InvalidParameter, "{}",
                             static_cast<int>(module));
  }
}

PneumaticsBaseSim::PneumaticsBaseSim(int module)
    : PneumaticsBaseSim{CANPort::CAN_S0, module} {}

PneumaticsBaseSim::PneumaticsBaseSim(CANPort busId, int module)
    : m_index{HALSIM_GetCANModuleIndex(static_cast<int>(busId), module)} {
  WPILIB_AssertMessage(m_index >= 0, "Invalid CAN bus {} or module {}",
                       static_cast<int>(busId), module);
}

PneumaticsBaseSim::PneumaticsBaseSim(const PneumaticsBase& module)
    : PneumaticsBaseSim{module.GetBusId(), module.GetModuleNumber()} {}
