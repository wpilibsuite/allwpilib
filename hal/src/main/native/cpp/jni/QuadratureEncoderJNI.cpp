// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <jni.h>

#include <cassert>

#include "HALUtil.hpp"
#include "org_wpilib_hardware_hal_QuadratureEncoderJNI.h"
#include "wpi/hal/QuadratureEncoder.h"

using namespace wpi::hal;

extern "C" {

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    initializeQuadratureEncoder
 * Signature: (IIZI)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_initializeQuadratureEncoder
  (JNIEnv* env, jclass, jint aChannel, jint bChannel, jboolean reverseDirection,
   jint encodingType)
{
  int32_t status = 0;
  auto encoder = HAL_InitializeQuadratureEncoder(
      aChannel, bChannel, reverseDirection,
      (HAL_QuadratureEncoderEncodingType)encodingType, &status);
  CheckStatusForceThrow(env, status);
  return (jint)encoder;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    freeQuadratureEncoder
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_freeQuadratureEncoder
  (JNIEnv* env, jclass, jint id)
{
  if (id != HAL_INVALID_HANDLE) {
    HAL_FreeQuadratureEncoder((HAL_QuadratureEncoderHandle)id);
  }
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    setQuadratureEncoderSimDevice
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_setQuadratureEncoderSimDevice
  (JNIEnv* env, jclass, jint handle, jint device)
{
  HAL_SetQuadratureEncoderSimDevice((HAL_QuadratureEncoderHandle)handle,
                                    (HAL_SimDeviceHandle)device);
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoder
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoder
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jint returnValue =
      HAL_GetQuadratureEncoder((HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderRaw
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderRaw
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jint returnValue =
      HAL_GetQuadratureEncoderRaw((HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getEncodingScaleFactor
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getEncodingScaleFactor
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jint returnValue = HAL_GetQuadratureEncoderEncodingScale(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    resetQuadratureEncoder
 * Signature: (I)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_resetQuadratureEncoder
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  HAL_ResetQuadratureEncoder((HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderStopped
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderStopped
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jboolean returnValue =
      HAL_GetQuadratureEncoderStopped((HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderDirection
 * Signature: (I)Z
 */
JNIEXPORT jboolean JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderDirection
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jboolean returnValue = HAL_GetQuadratureEncoderDirection(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderDistance
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderDistance
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jdouble returnValue = HAL_GetQuadratureEncoderDistance(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderRate
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderRate
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jdouble returnValue =
      HAL_GetQuadratureEncoderRate((HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    setQuadratureEncoderRateWindow
 * Signature: (II)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_setQuadratureEncoderRateWindow
  (JNIEnv* env, jclass, jint id, jint windowMilliseconds)
{
  int32_t status = 0;
  HAL_SetQuadratureEncoderRateWindow((HAL_QuadratureEncoderHandle)id,
                                     windowMilliseconds, &status);
  CheckStatus(env, status);
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    setQuadratureEncoderDistancePerPulse
 * Signature: (ID)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_setQuadratureEncoderDistancePerPulse
  (JNIEnv* env, jclass, jint id, jdouble value)
{
  int32_t status = 0;
  HAL_SetQuadratureEncoderDistancePerPulse((HAL_QuadratureEncoderHandle)id,
                                           value, &status);
  CheckStatus(env, status);
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    setQuadratureEncoderReverseDirection
 * Signature: (IZ)V
 */
JNIEXPORT void JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_setQuadratureEncoderReverseDirection
  (JNIEnv* env, jclass, jint id, jboolean value)
{
  int32_t status = 0;
  HAL_SetQuadratureEncoderReverseDirection((HAL_QuadratureEncoderHandle)id,
                                           value, &status);
  CheckStatus(env, status);
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderFPGAIndex
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderFPGAIndex
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jint returnValue = HAL_GetQuadratureEncoderFPGAIndex(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderEncodingScale
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderEncodingScale
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jint returnValue = HAL_GetQuadratureEncoderEncodingScale(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderDecodingScaleFactor
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderDecodingScaleFactor
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jdouble returnValue = HAL_GetQuadratureEncoderDecodingScaleFactor(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderDistancePerPulse
 * Signature: (I)D
 */
JNIEXPORT jdouble JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderDistancePerPulse
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jdouble returnValue = HAL_GetQuadratureEncoderDistancePerPulse(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

/*
 * Class:     org_wpilib_hardware_hal_QuadratureEncoderJNI
 * Method:    getQuadratureEncoderEncodingType
 * Signature: (I)I
 */
JNIEXPORT jint JNICALL
Java_org_wpilib_hardware_hal_QuadratureEncoderJNI_getQuadratureEncoderEncodingType
  (JNIEnv* env, jclass, jint id)
{
  int32_t status = 0;
  jint returnValue = HAL_GetQuadratureEncoderEncodingType(
      (HAL_QuadratureEncoderHandle)id, &status);
  CheckStatus(env, status);
  return returnValue;
}

}  // extern "C"
