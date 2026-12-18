// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <jni.h>

#include "CallbackStore.hpp"
#include "org_wpilib_hardware_hal_simulation_SystemcoreDataJNI.h"
#include "wpi/hal/simulation/SystemcoreData.h"
#include "wpi/util/jni_util.hpp"

using namespace wpi::hal;
using namespace wpi::util::java;

extern "C" {

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerVInVoltageCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerVInVoltageCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreVInVoltageCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelVInVoltageCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelVInVoltageCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(env, handle,
                                  &HALSIM_CancelSystemcoreVInVoltageCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getVInVoltage
 * Signature: ()D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getVInVoltage
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreVInVoltage();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setVInVoltage
 * Signature: (D)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setVInVoltage
  (JNIEnv*, jclass, jdouble value)
{
  HALSIM_SetSystemcoreVInVoltage(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerUserCurrent3V3Callback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerUserCurrent3V3Callback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreUserCurrent3V3Callback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelUserCurrent3V3Callback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelUserCurrent3V3Callback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreUserCurrent3V3Callback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getUserCurrent3V3
 * Signature: ()D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getUserCurrent3V3
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreUserCurrent3V3();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setUserCurrent3V3
 * Signature: (D)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setUserCurrent3V3
  (JNIEnv*, jclass, jdouble value)
{
  HALSIM_SetSystemcoreUserCurrent3V3(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerUserActive3V3Callback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerUserActive3V3Callback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreUserActive3V3Callback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelUserActive3V3Callback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelUserActive3V3Callback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreUserActive3V3Callback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getUserActive3V3
 * Signature: ()Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getUserActive3V3
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreUserActive3V3();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setUserActive3V3
 * Signature: (Z)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setUserActive3V3
  (JNIEnv*, jclass, jboolean value)
{
  HALSIM_SetSystemcoreUserActive3V3(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerUserFaults3V3Callback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerUserFaults3V3Callback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreUserFaults3V3Callback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelUserFaults3V3Callback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelUserFaults3V3Callback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreUserFaults3V3Callback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getUserFaults3V3
 * Signature: ()I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getUserFaults3V3
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreUserFaults3V3();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setUserFaults3V3
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setUserFaults3V3
  (JNIEnv*, jclass, jint value)
{
  HALSIM_SetSystemcoreUserFaults3V3(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerBrownoutVoltageCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerBrownoutVoltageCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreBrownoutVoltageCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelBrownoutVoltageCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelBrownoutVoltageCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreBrownoutVoltageCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getBrownoutVoltage
 * Signature: ()D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getBrownoutVoltage
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreBrownoutVoltage();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setBrownoutVoltage
 * Signature: (D)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setBrownoutVoltage
  (JNIEnv*, jclass, jdouble value)
{
  HALSIM_SetSystemcoreBrownoutVoltage(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerBrownoutRecoveryVoltageCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerBrownoutRecoveryVoltageCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreBrownoutRecoveryVoltageCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelBrownoutRecoveryVoltageCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelBrownoutRecoveryVoltageCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreBrownoutRecoveryVoltageCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getBrownoutRecoveryVoltage
 * Signature: ()D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getBrownoutRecoveryVoltage
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreBrownoutRecoveryVoltage();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setBrownoutRecoveryVoltage
 * Signature: (D)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setBrownoutRecoveryVoltage
  (JNIEnv*, jclass, jdouble value)
{
  HALSIM_SetSystemcoreBrownoutRecoveryVoltage(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerCANBusModeCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerCANBusModeCallback
  (JNIEnv* env, jclass, jint busId, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(env, busId, callback, initialNotify,
                               &HALSIM_RegisterSystemcoreCANBusModeCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelCANBusModeCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelCANBusModeCallback
  (JNIEnv* env, jclass, jint busId, jint handle)
{
  return sim::FreeCallback(env, handle, busId,
                           &HALSIM_CancelSystemcoreCANBusModeCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getCANBusMode
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getCANBusMode
  (JNIEnv*, jclass, jint busId)
{
  return HALSIM_GetSystemcoreCANBusMode(busId);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setCANBusMode
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setCANBusMode
  (JNIEnv*, jclass, jint busId, jint mode)
{
  HALSIM_SetSystemcoreCANBusMode(busId, static_cast<HAL_CANBusMode>(mode));
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerCPUTempCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerCPUTempCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify, &HALSIM_RegisterSystemcoreCPUTempCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelCPUTempCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelCPUTempCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(env, handle,
                                  &HALSIM_CancelSystemcoreCPUTempCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getCPUTemp
 * Signature: ()D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getCPUTemp
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreCPUTemp();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setCPUTemp
 * Signature: (D)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setCPUTemp
  (JNIEnv*, jclass, jdouble cpuTemp)
{
  HALSIM_SetSystemcoreCPUTemp(cpuTemp);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerCPUUtilizationCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerCPUUtilizationCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreCPUUtilizationCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelCPUUtilizationCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelCPUUtilizationCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreCPUUtilizationCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getCPUUtilization
 * Signature: ()D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getCPUUtilization
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreCPUUtilization();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setCPUUtilization
 * Signature: (D)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setCPUUtilization
  (JNIEnv*, jclass, jdouble cpuUtilization)
{
  HALSIM_SetSystemcoreCPUUtilization(cpuUtilization);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerRAMAvailableCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerRAMAvailableCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreRAMAvailableCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelRAMAvailableCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelRAMAvailableCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(env, handle,
                                  &HALSIM_CancelSystemcoreRAMAvailableCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getRAMAvailable
 * Signature: ()J
 */
JNIEXPORT jlong JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getRAMAvailable
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreRAMAvailable();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setRAMAvailable
 * Signature: (J)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setRAMAvailable
  (JNIEnv*, jclass, jlong ramAvailable)
{
  HALSIM_SetSystemcoreRAMAvailable(ramAvailable);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerStorageAvailableCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerStorageAvailableCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreStorageAvailableCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelStorageAvailableCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelStorageAvailableCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreStorageAvailableCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getStorageAvailable
 * Signature: ()J
 */
JNIEXPORT jlong JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getStorageAvailable
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreStorageAvailable();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setStorageAvailable
 * Signature: (J)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setStorageAvailable
  (JNIEnv*, jclass, jlong storageAvailable)
{
  HALSIM_SetSystemcoreStorageAvailable(storageAvailable);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerBrownoutCountCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerBrownoutCountCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreBrownoutCountCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelBrownoutCountCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelBrownoutCountCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(
      env, handle, &HALSIM_CancelSystemcoreBrownoutCountCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getBrownoutCount
 * Signature: ()I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getBrownoutCount
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreBrownoutCount();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setBrownoutCount
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setBrownoutCount
  (JNIEnv*, jclass, jint brownoutCount)
{
  HALSIM_SetSystemcoreBrownoutCount(brownoutCount);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    registerTeamNumberCallback
 * Signature: (Ljava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_registerTeamNumberCallback
  (JNIEnv* env, jclass, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallbackNoIndex(
      env, callback, initialNotify,
      &HALSIM_RegisterSystemcoreTeamNumberCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    cancelTeamNumberCallback
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_cancelTeamNumberCallback
  (JNIEnv* env, jclass, jint handle)
{
  return sim::FreeCallbackNoIndex(env, handle,
                                  &HALSIM_CancelSystemcoreTeamNumberCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getTeamNumber
 * Signature: ()I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getTeamNumber
  (JNIEnv*, jclass)
{
  return HALSIM_GetSystemcoreTeamNumber();
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setTeamNumber
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setTeamNumber
  (JNIEnv*, jclass, jint value)
{
  HALSIM_SetSystemcoreTeamNumber(value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    getSerialNumber
 * Signature: ()Ljava/lang/String;
 */
JNIEXPORT jstring JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_getSerialNumber
  (JNIEnv* env, jclass)
{
  WPI_String str;
  HALSIM_GetSystemcoreSerialNumber(&str);
  auto jstr = MakeJString(env, wpi::util::to_string_view(&str));
  WPI_FreeString(&str);
  return jstr;
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    setSerialNumber
 * Signature: (Ljava/lang/String;)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_setSerialNumber
  (JNIEnv* env, jclass, jstring serialNumber)
{
  JStringRef serialNumberJString{env, serialNumber};
  auto str = wpi::util::make_string(serialNumberJString);
  HALSIM_SetSystemcoreSerialNumber(&str);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_SystemcoreDataJNI
 * Method:    resetData
 * Signature: ()V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_SystemcoreDataJNI_resetData
  (JNIEnv*, jclass)
{
  HALSIM_ResetSystemcoreData();
}

}  // extern "C"
