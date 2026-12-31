// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <atomic>

#include "../PortsInternal.hpp"
#include "wpi/hal/PowerDistribution.h"
#include "wpi/hal/simulation/SimDataValue.hpp"

namespace wpi::hal {

class PowerDistributionData {
  HAL_SIMDATAVALUE_DEFINE_NAME(Initialized)
  HAL_SIMDATAVALUE_DEFINE_NAME(Temperature)
  HAL_SIMDATAVALUE_DEFINE_NAME(Voltage)
  HAL_SIMDATAVALUE_DEFINE_NAME(Current)

  static LLVM_ATTRIBUTE_ALWAYS_INLINE constexpr double GetCurrentDefault() {
    return 0.0;
  }

 public:
  std::atomic<HAL_PowerDistributionType> type{HAL_POWER_DISTRIBUTION_CTRE};

  SimDataValue<HAL_Bool, HAL_MakeBoolean, GetInitializedName> initialized{
      false};
  SimDataValue<double, HAL_MakeDouble, GetTemperatureName> temperature{0.0};
  SimDataValue<double, HAL_MakeDouble, GetVoltageName> voltage{12.0};
  SimDataValue<double, HAL_MakeDouble, GetCurrentName, GetCurrentDefault>
      current[NUM_PD_SIM_CHANNELS];

  virtual void ResetData();
};
extern PowerDistributionData* SimPowerDistributionData;
}  // namespace wpi::hal
