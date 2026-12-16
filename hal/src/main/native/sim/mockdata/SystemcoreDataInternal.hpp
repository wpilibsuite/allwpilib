// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include <string>

#include "../PortsInternal.hpp"
#include "wpi/hal/simulation/SimDataValue.hpp"
#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/util/spinlock.hpp"

namespace wpi::hal {
class SystemcoreData {
  HAL_SIMDATAVALUE_DEFINE_NAME(VInVoltage)
  HAL_SIMDATAVALUE_DEFINE_NAME(UserCurrent3V3)
  HAL_SIMDATAVALUE_DEFINE_NAME(UserActive3V3)
  HAL_SIMDATAVALUE_DEFINE_NAME(UserFaults3V3)
  HAL_SIMDATAVALUE_DEFINE_NAME(BrownoutVoltage)
  HAL_SIMDATAVALUE_DEFINE_NAME(BrownoutRecoveryVoltage)
  HAL_SIMDATAVALUE_DEFINE_NAME(CPUTemp)
  HAL_SIMDATAVALUE_DEFINE_NAME(TeamNumber)
  HAL_SIMDATAVALUE_DEFINE_NAME(CANBusMode)

  static inline HAL_Value MakeCANBusModeValue(HAL_CANBusMode value) {
    return HAL_MakeEnum(value);
  }
  static constexpr HAL_CANBusMode GetCANBusModeDefault() {
    return HAL_CAN_BUS_MODE_CLASSIC;
  }

  HAL_SIMDATAVALUE_DEFINE_NAME(CPUUtilization)
  HAL_SIMDATAVALUE_DEFINE_NAME(RAMAvailable)
  HAL_SIMDATAVALUE_DEFINE_NAME(StorageAvailable)
  HAL_SIMDATAVALUE_DEFINE_NAME(BrownoutCount)

  HAL_SIMCALLBACKREGISTRY_DEFINE_NAME(SerialNumber)

 public:
  // 3 GiB and 4 GiB: plausible free space on a Systemcore, and large enough to
  // need 64 bits.
  static constexpr int64_t kDefaultRAMAvailable = 3LL * 1024 * 1024 * 1024;
  static constexpr int64_t kDefaultStorageAvailable = 4LL * 1024 * 1024 * 1024;

  SimDataValue<double, HAL_MakeDouble, GetVInVoltageName> vInVoltage{12.0};
  SimDataValue<double, HAL_MakeDouble, GetUserCurrent3V3Name> userCurrent3V3{
      0.0};
  SimDataValue<HAL_Bool, HAL_MakeBoolean, GetUserActive3V3Name> userActive3V3{
      true};
  SimDataValue<int32_t, HAL_MakeInt, GetUserFaults3V3Name> userFaults3V3{0};
  SimDataValue<double, HAL_MakeDouble, GetBrownoutVoltageName> brownoutVoltage{
      6.75};
  SimDataValue<double, HAL_MakeDouble, GetBrownoutRecoveryVoltageName>
      brownoutRecoveryVoltage{7.25};
  SimDataValue<double, HAL_MakeDouble, GetCPUTempName> cpuTemp{45.0};
  SimDataValue<int32_t, HAL_MakeInt, GetTeamNumberName> teamNumber{0};
  SimDataValue<HAL_CANBusMode, MakeCANBusModeValue, GetCANBusModeName,
               GetCANBusModeDefault>
      canBusMode[NUM_SYSTEMCORE_CAN_BUSES];
  SimDataValue<double, HAL_MakeDouble, GetCPUUtilizationName> cpuUtilization{
      0.0};
  SimDataValue<int64_t, HAL_MakeLong, GetRAMAvailableName> ramAvailable{
      kDefaultRAMAvailable};
  SimDataValue<int64_t, HAL_MakeLong, GetStorageAvailableName> storageAvailable{
      kDefaultStorageAvailable};
  SimDataValue<int32_t, HAL_MakeInt, GetBrownoutCountName> brownoutCount{0};

  int32_t RegisterSerialNumberCallback(HAL_SystemcoreStringCallback callback,
                                       void* param, HAL_Bool initialNotify);
  void CancelSerialNumberCallback(int32_t uid);
  void GetSerialNumber(struct WPI_String* serialNumber);
  void SetSerialNumber(std::string_view serialNumber);

  virtual void ResetData();

 private:
  wpi::util::spinlock m_serialNumberMutex;
  std::string m_serialNumber;

  wpi::util::spinlock m_commentsMutex;
  std::string m_comments;

  SimCallbackRegistry<HAL_SystemcoreStringCallback, GetSerialNumberName>
      m_serialNumberCallbacks;
};
extern SystemcoreData* SimSystemcoreData;
}  // namespace wpi::hal
