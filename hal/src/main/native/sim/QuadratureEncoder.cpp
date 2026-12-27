// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/QuadratureEncoder.h"

#include "CounterInternal.hpp"
#include "HALInitializer.hpp"
#include "PortsInternal.hpp"
#include "mockdata/QuadratureEncoderDataInternal.hpp"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/HandlesInternal.hpp"
#include "wpi/hal/handles/LimitedHandleResource.hpp"

using namespace wpi::hal;

namespace {
struct QuadratureEncoder {
  HAL_Handle nativeHandle;
  HAL_FPGAQuadratureEncoderHandle fpgaHandle;
  HAL_CounterHandle counterHandle;
  HAL_QuadratureEncoderEncodingType encodingType;
  double distancePerPulse;
  uint8_t index;
};
struct Empty {};
}  // namespace

static LimitedHandleResource<HAL_QuadratureEncoderHandle, QuadratureEncoder,
                             NUM_QUADRATURE_ENCODERS + NUM_COUNTERS,
                             HAL_HandleEnum::QUADRATURE_ENCODER>*
    quadratureEncoderHandles;

static LimitedHandleResource<
    HAL_FPGAQuadratureEncoderHandle, Empty, NUM_QUADRATURE_ENCODERS,
    HAL_HandleEnum::FPGA_QUADRATURE_ENCODER>* fpgaQuadratureEncoderHandles;

namespace wpi::hal::init {
void InitializeQuadratureEncoder() {
  static LimitedHandleResource<HAL_FPGAQuadratureEncoderHandle, Empty,
                               NUM_QUADRATURE_ENCODERS,
                               HAL_HandleEnum::FPGA_QUADRATURE_ENCODER>
      feH;
  fpgaQuadratureEncoderHandles = &feH;
  static LimitedHandleResource<HAL_QuadratureEncoderHandle, QuadratureEncoder,
                               NUM_QUADRATURE_ENCODERS + NUM_COUNTERS,
                               HAL_HandleEnum::QUADRATURE_ENCODER>
      eH;
  quadratureEncoderHandles = &eH;
}
}  // namespace wpi::hal::init

namespace wpi::hal {
bool GetQuadratureEncoderBaseHandle(HAL_QuadratureEncoderHandle handle,
                                    HAL_FPGAQuadratureEncoderHandle* fpgaHandle,
                                    HAL_CounterHandle* counterHandle) {
  auto encoder = quadratureEncoderHandles->Get(handle);
  if (!encoder) {
    return false;
  }

  *fpgaHandle = encoder->fpgaHandle;
  *counterHandle = encoder->counterHandle;
  return true;
}
}  // namespace wpi::hal

extern "C" {
HAL_QuadratureEncoderHandle HAL_InitializeQuadratureEncoder(
    int32_t aChannel, int32_t bChannel, HAL_Bool reverseDirection,
    HAL_QuadratureEncoderEncodingType encodingType, int32_t* status) {
  wpi::hal::init::CheckInit();
  HAL_Handle nativeHandle = HAL_INVALID_HANDLE;
  if (encodingType ==
      HAL_QuadratureEncoderEncodingType::HAL_QUADRATURE_ENCODER_4X_ENCODING) {
    // k4x, allocate encoder
    nativeHandle = fpgaQuadratureEncoderHandles->Allocate();
  } else {
    // k2x or k1x, allocate counter
    nativeHandle = counterHandles->Allocate();
  }
  if (nativeHandle == HAL_INVALID_HANDLE) {
    *status = HAL_NO_AVAILABLE_RESOURCES;
    return HAL_INVALID_HANDLE;
  }
  auto handle = quadratureEncoderHandles->Allocate();
  if (handle == HAL_INVALID_HANDLE) {
    *status = HAL_NO_AVAILABLE_RESOURCES;
    return HAL_INVALID_HANDLE;
  }
  auto encoder = quadratureEncoderHandles->Get(handle);
  if (encoder == nullptr) {  // would only occur on thread issue
    *status = HAL_HANDLE_ERROR;
    return HAL_INVALID_HANDLE;
  }
  int16_t index = getHandleIndex(handle);
  SimQuadratureEncoderData[index].digitalChannelA = aChannel;
  SimQuadratureEncoderData[index].digitalChannelB = bChannel;
  SimQuadratureEncoderData[index].initialized = true;
  SimQuadratureEncoderData[index].reverseDirection = reverseDirection;
  SimQuadratureEncoderData[index].simDevice = 0;
  // TODO: Add encoding type to Sim data
  encoder->index = index;
  encoder->nativeHandle = nativeHandle;
  encoder->encodingType = encodingType;
  encoder->distancePerPulse = 1.0;
  if (encodingType ==
      HAL_QuadratureEncoderEncodingType::HAL_QUADRATURE_ENCODER_4X_ENCODING) {
    encoder->fpgaHandle = nativeHandle;
    encoder->counterHandle = HAL_INVALID_HANDLE;
  } else {
    encoder->fpgaHandle = HAL_INVALID_HANDLE;
    encoder->counterHandle = nativeHandle;
  }
  return handle;
}

void HAL_FreeQuadratureEncoder(HAL_QuadratureEncoderHandle encoderHandle) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  quadratureEncoderHandles->Free(encoderHandle);
  if (encoder == nullptr) {
    return;
  }
  if (isHandleType(encoder->nativeHandle,
                   HAL_HandleEnum::FPGA_QUADRATURE_ENCODER)) {
    fpgaQuadratureEncoderHandles->Free(encoder->nativeHandle);
  } else if (isHandleType(encoder->nativeHandle, HAL_HandleEnum::COUNTER)) {
    counterHandles->Free(encoder->nativeHandle);
  }
  SimQuadratureEncoderData[encoder->index].initialized = false;
}

void HAL_SetQuadratureEncoderSimDevice(HAL_QuadratureEncoderHandle handle,
                                       HAL_SimDeviceHandle device) {
  auto encoder = quadratureEncoderHandles->Get(handle);
  if (encoder == nullptr) {
    return;
  }
  SimQuadratureEncoderData[encoder->index].simDevice = device;
}

static inline int EncodingScaleFactor(QuadratureEncoder* encoder) {
  switch (encoder->encodingType) {
    case HAL_QUADRATURE_ENCODER_1X_ENCODING:
      return 1;
    case HAL_QUADRATURE_ENCODER_2X_ENCODING:
      return 2;
    case HAL_QUADRATURE_ENCODER_4X_ENCODING:
      return 4;
    default:
      return 0;
  }
}

static inline double DecodingScaleFactor(QuadratureEncoder* encoder) {
  switch (encoder->encodingType) {
    case HAL_QUADRATURE_ENCODER_1X_ENCODING:
      return 1.0;
    case HAL_QUADRATURE_ENCODER_2X_ENCODING:
      return 0.5;
    case HAL_QUADRATURE_ENCODER_4X_ENCODING:
      return 0.25;
    default:
      return 0.0;
  }
}

int32_t HAL_GetQuadratureEncoder(HAL_QuadratureEncoderHandle encoderHandle,
                                 int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimQuadratureEncoderData[encoder->index].count;
}
int32_t HAL_GetQuadratureEncoderRaw(HAL_QuadratureEncoderHandle encoderHandle,
                                    int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimQuadratureEncoderData[encoder->index].count /
         DecodingScaleFactor(encoder.get());
}
int32_t HAL_GetQuadratureEncoderEncodingScale(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return EncodingScaleFactor(encoder.get());
}
void HAL_ResetQuadratureEncoder(HAL_QuadratureEncoderHandle encoderHandle,
                                int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  SimQuadratureEncoderData[encoder->index].reset = true;
  SimQuadratureEncoderData[encoder->index].count = 0;
}
HAL_Bool HAL_GetQuadratureEncoderStopped(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimQuadratureEncoderData[encoder->index].rate == 0;
}
HAL_Bool HAL_GetQuadratureEncoderDirection(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimQuadratureEncoderData[encoder->index].direction;
}
double HAL_GetQuadratureEncoderDistance(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimQuadratureEncoderData[encoder->index].count *
         encoder->distancePerPulse;
}
double HAL_GetQuadratureEncoderRate(HAL_QuadratureEncoderHandle encoderHandle,
                                    int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return SimQuadratureEncoderData[encoder->index].rate;
}
void HAL_SetQuadratureEncoderRateWindow(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t windowMilliseconds,
    int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  if (windowMilliseconds < 5 || windowMilliseconds > 255) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  *status = 0;
}
void HAL_SetQuadratureEncoderDistancePerPulse(
    HAL_QuadratureEncoderHandle encoderHandle, double distancePerPulse,
    int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  if (distancePerPulse == 0.0) {
    *status =
        MakeError(HAL_PARAMETER_OUT_OF_RANGE, "distancePerPulse must not be 0");
    return;
  }
  encoder->distancePerPulse = distancePerPulse;
  SimQuadratureEncoderData[encoder->index].distancePerPulse = distancePerPulse;
}
void HAL_SetQuadratureEncoderReverseDirection(
    HAL_QuadratureEncoderHandle encoderHandle, HAL_Bool reverseDirection,
    int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return;
  }

  SimQuadratureEncoderData[encoder->index].reverseDirection = reverseDirection;
}
int32_t HAL_GetQuadratureEncoderFPGAIndex(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0;
  }

  return encoder->index;
}

double HAL_GetQuadratureEncoderDecodingScaleFactor(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0.0;
  }

  return DecodingScaleFactor(encoder.get());
}

double HAL_GetQuadratureEncoderDistancePerPulse(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return 0.0;
  }

  return SimQuadratureEncoderData[encoder->index].distancePerPulse;
}

HAL_QuadratureEncoderEncodingType HAL_GetQuadratureEncoderEncodingType(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = quadratureEncoderHandles->Get(encoderHandle);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
    return HAL_QUADRATURE_ENCODER_4X_ENCODING;  // default to k4x
  }

  return encoder->encodingType;
}
}  // extern "C"
