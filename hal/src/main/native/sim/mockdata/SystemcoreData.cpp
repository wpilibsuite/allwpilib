// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <string>

#include "SystemcoreDataInternal.hpp"
#include "wpi/util/string.hpp"

using namespace wpi::hal;

namespace wpi::hal::init {
void InitializeSystemcoreData() {
  static SystemcoreData srrd;
  ::wpi::hal::SimSystemcoreData = &srrd;
}
}  // namespace wpi::hal::init

SystemcoreData* wpi::hal::SimSystemcoreData;
void SystemcoreData::ResetData() {
  vInVoltage.Reset(12.0);
  userCurrent3V3.Reset(0.0);
  userActive3V3.Reset(true);
  userFaults3V3.Reset(0);
  brownoutVoltage.Reset(6.75);
  brownoutRecoveryVoltage.Reset(7.25);
  cpuTemp.Reset(45.0);
  teamNumber.Reset(0);
  for (auto& mode : canBusMode) {
    mode.Reset(HAL_CAN_BUS_MODE_CLASSIC);
  }
  cpuUtilization.Reset(0.0);
  ramAvailable.Reset(kDefaultRAMAvailable);
  storageAvailable.Reset(kDefaultStorageAvailable);
  brownoutCount.Reset(0);
  {
    std::scoped_lock lock(m_serialNumberMutex);
    m_serialNumber.clear();
  }
  m_comments = "";
}

int32_t SystemcoreData::RegisterSerialNumberCallback(
    HAL_SystemcoreStringCallback callback, void* param,
    HAL_Bool initialNotify) {
  std::unique_lock lock(m_serialNumberMutex);
  int32_t uid = m_serialNumberCallbacks.Register(callback, param);
  if (initialNotify) {
    auto value = m_serialNumber;
    lock.unlock();
    m_serialNumberCallbacks.InvokeOne(uid, value.c_str(), value.size());
  }
  return uid;
}

void SystemcoreData::CancelSerialNumberCallback(int32_t uid) {
  m_serialNumberCallbacks.Cancel(uid);
}

void SystemcoreData::GetSerialNumber(struct WPI_String* serialNumber) {
  std::scoped_lock lock(m_serialNumberMutex);
  auto write = WPI_AllocateString(serialNumber, m_serialNumber.size());
  m_serialNumber.copy(write, m_serialNumber.size());
}

void SystemcoreData::SetSerialNumber(std::string_view serialNumber) {
  // Limit serial number to 16 characters internally
  // Raspberry Pi serial number should be 16 characters
  if (serialNumber.size() > 16) {
    serialNumber = serialNumber.substr(0, 16);
  }
  std::string value{serialNumber};
  std::unique_lock lock(m_serialNumberMutex);
  m_serialNumber = value;
  auto notify = m_serialNumberCallbacks.Snapshot();
  lock.unlock();
  notify(value.c_str(), value.size());
}

extern "C" {
void HALSIM_ResetSystemcoreData(void) {
  SimSystemcoreData->ResetData();
}

#define DEFINE_CAPI(TYPE, CAPINAME, LOWERNAME)                             \
  HAL_SIMDATAVALUE_DEFINE_CAPI_NOINDEX(TYPE, HALSIM, Systemcore##CAPINAME, \
                                       SimSystemcoreData, LOWERNAME)

DEFINE_CAPI(double, VInVoltage, vInVoltage)
DEFINE_CAPI(double, UserCurrent3V3, userCurrent3V3)
DEFINE_CAPI(HAL_Bool, UserActive3V3, userActive3V3)
DEFINE_CAPI(int32_t, UserFaults3V3, userFaults3V3)
DEFINE_CAPI(double, BrownoutVoltage, brownoutVoltage)
DEFINE_CAPI(double, BrownoutRecoveryVoltage, brownoutRecoveryVoltage)
DEFINE_CAPI(double, CPUTemp, cpuTemp)
DEFINE_CAPI(int32_t, TeamNumber, teamNumber)
DEFINE_CAPI(double, CPUUtilization, cpuUtilization)
DEFINE_CAPI(int64_t, RAMAvailable, ramAvailable)
DEFINE_CAPI(int64_t, StorageAvailable, storageAvailable)
DEFINE_CAPI(int32_t, BrownoutCount, brownoutCount)

int32_t HALSIM_RegisterSystemcoreCANBusModeCallback(int32_t busId,
                                                    HAL_NotifyCallback callback,
                                                    void* param,
                                                    HAL_Bool initialNotify) {
  if (busId < 0 || busId >= NUM_SYSTEMCORE_CAN_BUSES) {
    return 0;
  }
  return SimSystemcoreData->canBusMode[busId].RegisterCallback(callback, param,
                                                               initialNotify);
}
void HALSIM_CancelSystemcoreCANBusModeCallback(int32_t busId, int32_t uid) {
  if (busId < 0 || busId >= NUM_SYSTEMCORE_CAN_BUSES) {
    return;
  }
  SimSystemcoreData->canBusMode[busId].CancelCallback(uid);
}
HAL_CANBusMode HALSIM_GetSystemcoreCANBusMode(int32_t busId) {
  if (busId < 0 || busId >= NUM_SYSTEMCORE_CAN_BUSES) {
    return HAL_CAN_BUS_MODE_UNKNOWN;
  }
  return SimSystemcoreData->canBusMode[busId];
}
void HALSIM_SetSystemcoreCANBusMode(int32_t busId, HAL_CANBusMode mode) {
  if (busId < 0 || busId >= NUM_SYSTEMCORE_CAN_BUSES) {
    return;
  }
  SimSystemcoreData->canBusMode[busId] = mode;
}

int32_t HALSIM_RegisterSystemcoreSerialNumberCallback(
    HAL_SystemcoreStringCallback callback, void* param,
    HAL_Bool initialNotify) {
  return SimSystemcoreData->RegisterSerialNumberCallback(callback, param,
                                                         initialNotify);
}
void HALSIM_CancelSystemcoreSerialNumberCallback(int32_t uid) {
  return SimSystemcoreData->CancelSerialNumberCallback(uid);
}
void HALSIM_GetSystemcoreSerialNumber(struct WPI_String* serialNumber) {
  SimSystemcoreData->GetSerialNumber(serialNumber);
}
void HALSIM_SetSystemcoreSerialNumber(const struct WPI_String* serialNumber) {
  SimSystemcoreData->SetSerialNumber(wpi::util::to_string_view(serialNumber));
}

void HALSIM_RegisterSystemcoreAllCallbacks(HAL_NotifyCallback callback,
                                           void* param, HAL_Bool initialNotify);

#define REGISTER(NAME) \
  SimSystemcoreData->NAME.RegisterCallback(callback, param, initialNotify)

void HALSIM_RegisterSystemcoreAllCallbacks(HAL_NotifyCallback callback,
                                           void* param,
                                           HAL_Bool initialNotify) {
  REGISTER(vInVoltage);
  REGISTER(userCurrent3V3);
  REGISTER(userActive3V3);
  REGISTER(userFaults3V3);
  REGISTER(brownoutVoltage);
  REGISTER(brownoutRecoveryVoltage);
  REGISTER(cpuTemp);
  REGISTER(cpuUtilization);
  REGISTER(ramAvailable);
  REGISTER(storageAvailable);
  REGISTER(brownoutCount);
}
}  // extern "C"
