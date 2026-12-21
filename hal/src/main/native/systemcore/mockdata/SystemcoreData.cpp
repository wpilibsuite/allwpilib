// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/simulation/SystemcoreData.h"

#include "wpi/hal/simulation/SimDataValue.hpp"

extern "C" {
void HALSIM_ResetSystemcoreData(void) {}

#define DEFINE_CAPI(TYPE, CAPINAME, RETURN) \
  HAL_SIMDATAVALUE_STUB_CAPI_NOINDEX(TYPE, HALSIM, Systemcore##CAPINAME, RETURN)

DEFINE_CAPI(double, VInVoltage, 0)
DEFINE_CAPI(double, UserCurrent3V3, 0)
DEFINE_CAPI(HAL_Bool, UserActive3V3, false)
DEFINE_CAPI(int32_t, UserFaults3V3, 0)
DEFINE_CAPI(double, BrownoutVoltage, 6.75)
DEFINE_CAPI(double, BrownoutRecoveryVoltage, 7.25)
DEFINE_CAPI(double, CPUTemp, 45.0)
DEFINE_CAPI(int32_t, TeamNumber, 0)
DEFINE_CAPI(double, CPUUtilization, 0)
DEFINE_CAPI(int64_t, RAMAvailable, 0)
DEFINE_CAPI(int64_t, StorageAvailable, 0)
DEFINE_CAPI(int32_t, BrownoutCount, 0)

HAL_SIMDATAVALUE_STUB_CAPI(HAL_CANBusMode, HALSIM, SystemcoreCANBusMode,
                           HAL_CAN_BUS_MODE_UNKNOWN)

int32_t HALSIM_RegisterSystemcoreSerialNumberCallback(
    HAL_SystemcoreStringCallback callback, void* param,
    HAL_Bool initialNotify) {
  return 0;
}
void HALSIM_CancelSystemcoreSerialNumberCallback(int32_t uid) {}
void HALSIM_GetSystemcoreSerialNumber(struct WPI_String* serialNumber) {
  WPI_AllocateString(serialNumber, 0);
}
void HALSIM_SetSystemcoreSerialNumber(const struct WPI_String* serialNumber) {}

void HALSIM_RegisterSystemcoreAllCallbacks(HAL_NotifyCallback callback,
                                           void* param,
                                           HAL_Bool initialNotify) {}
}  // extern "C"
