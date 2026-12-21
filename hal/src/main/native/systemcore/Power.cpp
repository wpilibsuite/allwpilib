// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/Power.h"

#include <cmath>

#include "HALInitializer.hpp"
#include "mrclib/Systemcore.h"
#include "wpi/hal/Errors.h"

using namespace wpi::hal;

namespace wpi::hal {

static void initializePower(int32_t* status) {
  wpi::hal::init::CheckInit();
}

}  // namespace wpi::hal

namespace wpi::hal::init {
void InitializePower() {}
}  // namespace wpi::hal::init

extern "C" {

double HAL_GetVinVoltage(int32_t* status) {
  float voltage = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetBatteryVoltage(&voltage);
  if (mrcStatus != MRC_STATUS_SUCCESS) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return voltage;
}

double HAL_GetUserCurrent3V3(int32_t* status) {
  initializePower(status);
  double current = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetCurrent3v3(&current);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return current;
}

// The system server reports 3.3V rail faults as its "io" fault. Returns false
// when there is no reading; status is only set to an error on failure, not
// while waiting for the first reading.
static bool GetIOFaults(MRC_IOFaults* faults, int32_t* status) {
  initializePower(status);
  MRC_Status mrcStatus = MRC_Systemcore_GetIOFaults(faults);
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return false;
  }
  *status = HAL_SUCCESS;
  return mrcStatus == MRC_STATUS_SUCCESS;
}

HAL_Bool HAL_GetUserActive3V3(int32_t* status) {
  MRC_IOFaults faults{};
  if (!GetIOFaults(&faults, status)) {
    return false;
  }
  return !faults.io;
}

int32_t HAL_GetUserCurrentFaults3V3(int32_t* status) {
  MRC_IOFaults faults{};
  if (!GetIOFaults(&faults, status)) {
    return 0;
  }
  return faults.ioCount;
}

void HAL_SetBrownoutVoltages(double brownoutVoltage, double recoveryVoltage,
                             int32_t* status) {
  initializePower(status);
  constexpr double MILLIVOLTS_PER_VOLT = 1000.0;
  constexpr double BROWNOUT_VOLTAGE_MIN =
      MRC_SYSTEMCORE_BROWNOUT_VOLTAGE_MIN_MV / MILLIVOLTS_PER_VOLT;
  constexpr double BROWNOUT_VOLTAGE_MAX =
      MRC_SYSTEMCORE_BROWNOUT_VOLTAGE_MAX_MV / MILLIVOLTS_PER_VOLT;
  constexpr double RECOVERY_VOLTAGE_MAX =
      MRC_SYSTEMCORE_BROWNOUT_RECOVERY_VOLTAGE_MAX_MV / MILLIVOLTS_PER_VOLT;
  if (!std::isfinite(brownoutVoltage) || !std::isfinite(recoveryVoltage) ||
      brownoutVoltage < BROWNOUT_VOLTAGE_MIN ||
      brownoutVoltage > BROWNOUT_VOLTAGE_MAX ||
      recoveryVoltage < BROWNOUT_VOLTAGE_MIN ||
      recoveryVoltage > RECOVERY_VOLTAGE_MAX) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  auto brownoutMillivolts = std::lround(brownoutVoltage * MILLIVOLTS_PER_VOLT);
  auto recoveryMillivolts = std::lround(recoveryVoltage * MILLIVOLTS_PER_VOLT);
  if (recoveryMillivolts <
      brownoutMillivolts +
          MRC_SYSTEMCORE_BROWNOUT_RECOVERY_VOLTAGE_MIN_DELTA_MV) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  MRC_Status mrcStatus = MRC_Systemcore_SetBrownoutVoltages(brownoutMillivolts,
                                                            recoveryMillivolts);
  if (mrcStatus == MRC_STATUS_PARAMETER_OUT_OF_RANGE) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
  } else if (mrcStatus != MRC_STATUS_SUCCESS) {
    *status = HAL_INCOMPATIBLE_STATE;
  } else {
    *status = HAL_SUCCESS;
  }
}

double HAL_GetCPUTemp(int32_t* status) {
  initializePower(status);
  double temperature = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetCPUTemp(&temperature);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return temperature;
}

}  // extern "C"
