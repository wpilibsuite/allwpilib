// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <jni.h>

#include "CallbackStore.hpp"
#include "org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI.h"
#include "wpi/hal/simulation/QuadratureEncoderData.h"

using namespace wpi::hal;

extern "C" {

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerInitializedCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerInitializedCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(
      env, index, callback, initialNotify,
      &HALSIM_RegisterQuadratureEncoderInitializedCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelInitializedCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelInitializedCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(env, handle, index,
                           &HALSIM_CancelQuadratureEncoderInitializedCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getInitialized
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getInitialized
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderInitialized(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setInitialized
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setInitialized
  (JNIEnv*, jclass, jint index, jboolean value)
{
  HALSIM_SetQuadratureEncoderInitialized(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerCountCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerCountCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(env, index, callback, initialNotify,
                               &HALSIM_RegisterQuadratureEncoderCountCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelCountCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelCountCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(env, handle, index,
                           &HALSIM_CancelQuadratureEncoderCountCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getCount
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getCount
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderCount(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setCount
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setCount
  (JNIEnv*, jclass, jint index, jint value)
{
  HALSIM_SetQuadratureEncoderCount(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerRateCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerRateCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(env, index, callback, initialNotify,
                               &HALSIM_RegisterQuadratureEncoderRateCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelRateCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelRateCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(env, handle, index,
                           &HALSIM_CancelQuadratureEncoderRateCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerResetCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerResetCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(env, index, callback, initialNotify,
                               &HALSIM_RegisterQuadratureEncoderResetCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelResetCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelResetCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(env, handle, index,
                           &HALSIM_CancelQuadratureEncoderResetCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getReset
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getReset
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderReset(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setReset
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setReset
  (JNIEnv*, jclass, jint index, jboolean value)
{
  HALSIM_SetQuadratureEncoderReset(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerDirectionCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerDirectionCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(
      env, index, callback, initialNotify,
      &HALSIM_RegisterQuadratureEncoderDirectionCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelDirectionCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelDirectionCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(env, handle, index,
                           &HALSIM_CancelQuadratureEncoderDirectionCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getDirection
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getDirection
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderDirection(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setDirection
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setDirection
  (JNIEnv*, jclass, jint index, jboolean value)
{
  HALSIM_SetQuadratureEncoderDirection(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerReverseDirectionCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerReverseDirectionCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(
      env, index, callback, initialNotify,
      &HALSIM_RegisterQuadratureEncoderReverseDirectionCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelReverseDirectionCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelReverseDirectionCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(
      env, handle, index,
      &HALSIM_CancelQuadratureEncoderReverseDirectionCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getReverseDirection
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getReverseDirection
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderReverseDirection(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setReverseDirection
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setReverseDirection
  (JNIEnv*, jclass, jint index, jboolean value)
{
  HALSIM_SetQuadratureEncoderReverseDirection(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    registerDistancePerPulseCallback
 * Signature: (ILjava/lang/Object;Z)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_registerDistancePerPulseCallback
  (JNIEnv* env, jclass, jint index, jobject callback, jboolean initialNotify)
{
  return sim::AllocateCallback(
      env, index, callback, initialNotify,
      &HALSIM_RegisterQuadratureEncoderDistancePerPulseCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    cancelDistancePerPulseCallback
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_cancelDistancePerPulseCallback
  (JNIEnv* env, jclass, jint index, jint handle)
{
  return sim::FreeCallback(
      env, handle, index,
      &HALSIM_CancelQuadratureEncoderDistancePerPulseCallback);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getDistancePerPulse
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getDistancePerPulse
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderDistancePerPulse(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setDistancePerPulse
 * Signature: (ID)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setDistancePerPulse
  (JNIEnv*, jclass, jint index, jdouble value)
{
  HALSIM_SetQuadratureEncoderDistancePerPulse(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setDistance
 * Signature: (ID)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setDistance
  (JNIEnv*, jclass, jint index, jdouble value)
{
  HALSIM_SetQuadratureEncoderDistance(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getDistance
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getDistance
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderDistance(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    setRate
 * Signature: (ID)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_setRate
  (JNIEnv*, jclass, jint index, jdouble value)
{
  HALSIM_SetQuadratureEncoderRate(index, value);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    getRate
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_getRate
  (JNIEnv*, jclass, jint index)
{
  return HALSIM_GetQuadratureEncoderRate(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    resetData
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_resetData
  (JNIEnv*, jclass, jint index)
{
  HALSIM_ResetQuadratureEncoderData(index);
}

/*
 * Class:     org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI
 * Method:    findForChannel
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_simulation_QuadratureEncoderDataJNI_findForChannel
  (JNIEnv*, jclass, jint channel)
{
  return HALSIM_FindQuadratureEncoderForChannel(channel);
}

}  // extern "C"
