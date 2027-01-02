// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <jni.h>

#include "HALUtil.hpp"
#include "org_wpilib_hardware_hal_PowerDistributionJNI.h"
#include "wpi/hal/PowerDistribution.h"
#include "wpi/util/jni_util.hpp"

using namespace wpi::hal;

static_assert(org_wpilib_hardware_hal_PowerDistributionJNI_AUTOMATIC_TYPE ==
              HAL_PowerDistributionType::HAL_POWER_DISTRIBUTION_AUTOMATIC);
static_assert(org_wpilib_hardware_hal_PowerDistributionJNI_CTRE_TYPE ==
              HAL_PowerDistributionType::HAL_POWER_DISTRIBUTION_CTRE);
static_assert(org_wpilib_hardware_hal_PowerDistributionJNI_REV_TYPE ==
              HAL_PowerDistributionType::HAL_POWER_DISTRIBUTION_REV);
static_assert(org_wpilib_hardware_hal_PowerDistributionJNI_DEFAULT_MODULE ==
              HAL_DEFAULT_POWER_DISTRIBUTION_MODULE);

extern "C" {

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    initialize
 * Signature: (III)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_initialize
  (JNIEnv* env, jclass, jint busId, jint module, jint type)
{
  int32_t status = 0;
  auto stack = wpi::util::java::GetJavaStackTrace(env, "org.wpilib");
  auto handle = HAL_InitializePowerDistribution(
      busId, module, static_cast<HAL_PowerDistributionType>(type),
      stack.c_str(), &status);
  CheckStatusForceThrow(env, status);
  return static_cast<jint>(handle);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    free
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_free
  (JNIEnv*, jclass, jint handle)
{
  if (handle != HAL_INVALID_HANDLE) {
    HAL_CleanPowerDistribution(handle);
  }
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    isConnected
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_isConnected
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  auto result = HAL_IsPowerDistributionConnected(handle, &status);
  CheckStatus(env, status, false);
  return result;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getModuleNumber
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getModuleNumber
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  auto result = HAL_GetPowerDistributionModuleNumber(handle, &status);
  CheckStatus(env, status, false);
  return result;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    checkChannel
 * Signature: (II)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_checkChannel
  (JNIEnv* env, jclass, jint handle, jint channel)
{
  return HAL_CheckPowerDistributionChannel(handle, channel);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    checkModule
 * Signature: (II)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_checkModule
  (JNIEnv* env, jclass, jint module, jint type)
{
  return HAL_CheckPowerDistributionModule(
      module, static_cast<HAL_PowerDistributionType>(type));
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getType
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getType
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  auto result = HAL_GetPowerDistributionType(handle, &status);
  CheckStatus(env, status);
  return result;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getNumChannels
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getNumChannels
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  auto result = HAL_GetPowerDistributionNumChannels(handle, &status);
  CheckStatus(env, status);
  return result;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getTemperature
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getTemperature
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double temperature = HAL_GetPowerDistributionTemperature(handle, &status);
  CheckStatus(env, status, false);
  return temperature;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getVoltage
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getVoltage
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double voltage = HAL_GetPowerDistributionVoltage(handle, &status);
  CheckStatus(env, status, false);
  return voltage;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getChannelCurrent
 * Signature: (II)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getChannelCurrent
  (JNIEnv* env, jclass, jint handle, jint channel)
{
  int32_t status = 0;
  double current =
      HAL_GetPowerDistributionChannelCurrent(handle, channel, &status);
  CheckStatus(env, status, false);
  return current;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getAllCurrents
 * Signature: (I)[D
 */
JNIEXPORT jdoubleArray JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getAllCurrents
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  int32_t size = HAL_GetPowerDistributionNumChannels(handle, &status);
  wpi::util::SmallVector<double, 24> storage;
  storage.resize_for_overwrite(size);

  HAL_GetPowerDistributionAllChannelCurrents(handle, storage.data(), size,
                                             &status);
  if (!CheckStatus(env, status, false)) {
    return nullptr;
  }

  return wpi::util::java::MakeJDoubleArray(env, storage);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getTotalCurrent
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getTotalCurrent
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double current = HAL_GetPowerDistributionTotalCurrent(handle, &status);
  CheckStatus(env, status, false);
  return current;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getTotalPower
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getTotalPower
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double power = HAL_GetPowerDistributionTotalPower(handle, &status);
  CheckStatus(env, status, false);
  return power;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getTotalEnergy
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getTotalEnergy
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double energy = HAL_GetPowerDistributionTotalEnergy(handle, &status);
  CheckStatus(env, status, false);
  return energy;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    resetTotalEnergy
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_resetTotalEnergy
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  HAL_ResetPowerDistributionTotalEnergy(handle, &status);
  CheckStatus(env, status, false);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    clearStickyFaults
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_clearStickyFaults
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  HAL_ClearPowerDistributionStickyFaults(handle, &status);
  CheckStatus(env, status, false);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    setSwitchableChannel
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_setSwitchableChannel
  (JNIEnv* env, jclass, jint handle, jboolean enabled)
{
  int32_t status = 0;
  HAL_SetPowerDistributionSwitchableChannel(handle, enabled, &status);
  CheckStatus(env, status, false);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getSwitchableChannel
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getSwitchableChannel
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  auto state = HAL_GetPowerDistributionSwitchableChannel(handle, &status);
  CheckStatus(env, status, false);
  return state;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getVoltageNoError
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getVoltageNoError
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double voltage = HAL_GetPowerDistributionVoltage(handle, &status);
  return voltage;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getChannelCurrentNoError
 * Signature: (II)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getChannelCurrentNoError
  (JNIEnv* env, jclass, jint handle, jint channel)
{
  int32_t status = 0;
  double current =
      HAL_GetPowerDistributionChannelCurrent(handle, channel, &status);
  return current;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getAllCurrentsNoError
 * Signature: (I)[D
 */
JNIEXPORT jdoubleArray JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getAllCurrentsNoError
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  int32_t size = HAL_GetPowerDistributionNumChannels(handle, &status);
  wpi::util::SmallVector<double, 24> storage;
  storage.resize(size);
  HAL_GetPowerDistributionAllChannelCurrents(handle, storage.data(), size,
                                             &status);
  return wpi::util::java::MakeJDoubleArray(env, storage);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getTotalCurrentNoError
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getTotalCurrentNoError
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  double current = HAL_GetPowerDistributionTotalCurrent(handle, &status);
  return current;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    setSwitchableChannelNoError
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_setSwitchableChannelNoError
  (JNIEnv* env, jclass, jint handle, jboolean enabled)
{
  int32_t status = 0;
  HAL_SetPowerDistributionSwitchableChannel(handle, enabled, &status);
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getSwitchableChannelNoError
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getSwitchableChannelNoError
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  auto state = HAL_GetPowerDistributionSwitchableChannel(handle, &status);
  return state;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getStickyFaultsNative
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getStickyFaultsNative
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  HAL_PowerDistributionStickyFaults halFaults;
  std::memset(&halFaults, 0, sizeof(halFaults));
  HAL_GetPowerDistributionStickyFaults(handle, &halFaults, &status);
  CheckStatus(env, status, false);
  jint faults;
  static_assert(sizeof(faults) == sizeof(halFaults));
  std::memcpy(&faults, &halFaults, sizeof(faults));
  return faults;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getFaultsNative
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getFaultsNative
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  HAL_PowerDistributionFaults halFaults;
  std::memset(&halFaults, 0, sizeof(halFaults));
  HAL_GetPowerDistributionFaults(handle, &halFaults, &status);
  CheckStatus(env, status, false);
  jint faults;
  static_assert(sizeof(faults) == sizeof(halFaults));
  std::memcpy(&faults, &halFaults, sizeof(faults));
  return faults;
}

/*
 * Class:     org_wpilib_hardware_hal_PowerDistributionJNI
 * Method:    getVersion
 * Signature: (I)Ljava/lang/Object;
 */
JNIEXPORT jobject JNICALL
Java_org_wpilib_hardware_hal_PowerDistributionJNI_getVersion
  (JNIEnv* env, jclass, jint handle)
{
  int32_t status = 0;
  HAL_PowerDistributionVersion version;
  std::memset(&version, 0, sizeof(version));
  HAL_GetPowerDistributionVersion(handle, &version, &status);
  CheckStatus(env, status, false);
  return CreatePowerDistributionVersion(
      env, version.firmwareMajor, version.firmwareMinor, version.firmwareFix,
      version.hardwareMinor, version.hardwareMajor, version.uniqueId);
}

}  // extern "C"
