// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/QuadratureEncoder.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>

#include "HALInitializer.hpp"
#include "PortsInternal.hpp"
#include "SmartIo.hpp"
#include "wpi/hal/ErrorHandling.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/DigitalHandleResource.hpp"
#include "wpi/hal/monotonic_clock.hpp"

using namespace wpi::hal;

namespace {
struct QuadratureEncoder {
  HAL_QuadratureEncoderHandle handle{HAL_INVALID_HANDLE};
  HAL_DigitalHandle aPortHandle{HAL_INVALID_HANDLE};
  HAL_DigitalHandle bPortHandle{HAL_INVALID_HANDLE};
  std::shared_ptr<SmartIo> aPort;
  std::shared_ptr<SmartIo> bPort;

  HAL_QuadratureEncoderEncodingType encodingType{
      HAL_QUADRATURE_ENCODER_4X_ENCODING};
  bool reverseDirection{false};
  double distancePerPulse{1.0};

  int32_t resetCount{0};
  int32_t lastRawCount{0};
  bool hasLastCount{false};
  bool direction{false};
  bool hasDirection{false};
};

DigitalHandleResource<HAL_QuadratureEncoderHandle, QuadratureEncoder,
                      NUM_SMART_IO>* quadratureEncoderHandles;

int EncodingScaleFactor(const QuadratureEncoder& encoder) {
  switch (encoder.encodingType) {
    case HAL_QUADRATURE_ENCODER_1X_ENCODING:
      return 4;
    case HAL_QUADRATURE_ENCODER_2X_ENCODING:
      return 2;
    case HAL_QUADRATURE_ENCODER_4X_ENCODING:
      return 1;
    default:
      return 0;
  }
}

double DecodingScaleFactor(const QuadratureEncoder& encoder) {
  switch (encoder.encodingType) {
    case HAL_QUADRATURE_ENCODER_1X_ENCODING:
      return 1.0 / 4.0;
    case HAL_QUADRATURE_ENCODER_2X_ENCODING:
      return 1.0 / 2.0;
    case HAL_QUADRATURE_ENCODER_4X_ENCODING:
      return 1.0;
    default:
      return 0.0;
  }
}

bool IsValidEncodingType(HAL_QuadratureEncoderEncodingType encodingType) {
  return encodingType == HAL_QUADRATURE_ENCODER_1X_ENCODING ||
         encodingType == HAL_QUADRATURE_ENCODER_2X_ENCODING ||
         encodingType == HAL_QUADRATURE_ENCODER_4X_ENCODING;
}

bool IsValidChannelPair(int32_t aChannel, int32_t bChannel) {
  return aChannel >= 0 && aChannel < NUM_SMART_IO && aChannel % 2 == 0 &&
         bChannel == aChannel + 1;
}

std::shared_ptr<QuadratureEncoder> GetQuadratureEncoder(
    HAL_QuadratureEncoderHandle handle, int32_t* status) {
  auto encoder =
      quadratureEncoderHandles->Get(handle, HAL_HandleEnum::QUADRATURE_ENCODER);
  if (encoder == nullptr) {
    *status = HAL_HANDLE_ERROR;
  }
  return encoder;
}

int32_t ReadRawCount(QuadratureEncoder& encoder, int32_t* status) {
  int32_t count = 0;
  *status = encoder.aPort->GetQuadrature(&count);
  if (*status != 0) {
    return 0;
  }

  if (encoder.hasLastCount && count != encoder.lastRawCount) {
    int64_t delta = static_cast<int64_t>(count) - encoder.lastRawCount;
    encoder.direction = delta > 0;
    if (encoder.reverseDirection) {
      encoder.direction = !encoder.direction;
    }
    encoder.hasDirection = true;
  }
  encoder.lastRawCount = count;
  encoder.hasLastCount = true;

  int64_t rawCount = static_cast<int64_t>(count) - encoder.resetCount;
  if (encoder.reverseDirection) {
    rawCount = -rawCount;
  }
  return static_cast<int32_t>(rawCount);
}

int32_t GetScaledCount(const QuadratureEncoder& encoder, int32_t rawCount) {
  return static_cast<int32_t>(rawCount * DecodingScaleFactor(encoder));
}

void ReleaseQuadratureEncoderPorts(
    const std::shared_ptr<QuadratureEncoder>& encoder) {
  auto aPortHandle = encoder->aPortHandle;
  auto bPortHandle = encoder->bPortHandle;

  quadratureEncoderHandles->Free(encoder->handle,
                                 HAL_HandleEnum::QUADRATURE_ENCODER);

  // Wait for no other object to hold this encoder handle. The object
  // retains the ports until the last shared reference is released, so getters
  // already in progress can finish safely.
  auto start = wpi::hal::monotonic_clock::now();
  bool timeoutReported = false;
  while (encoder.use_count() != 1) {
    auto current = wpi::hal::monotonic_clock::now();
    if (!timeoutReported && start + std::chrono::seconds(1) < current) {
      std::puts("Quadrature encoder handle free taking longer than expected");
      std::fflush(stdout);
      timeoutReported = true;
    }
    std::this_thread::yield();
  }

  // Release the SmartIO objects before making their handles available for
  // reallocation. This ensures their destructors cannot close a newly
  // allocated resource on the same channels.
  encoder->aPort.reset();
  encoder->bPort.reset();
  smartIoHandles->Free(aPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
  smartIoHandles->Free(bPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
}
}  // namespace

namespace wpi::hal::init {
void InitializeQuadratureEncoder() {
  static DigitalHandleResource<HAL_QuadratureEncoderHandle, QuadratureEncoder,
                               NUM_SMART_IO>
      eH;
  quadratureEncoderHandles = &eH;
}
}  // namespace wpi::hal::init

extern "C" {
HAL_QuadratureEncoderHandle HAL_InitializeQuadratureEncoder(
    int32_t aChannel, int32_t bChannel, HAL_Bool reverseDirection,
    HAL_QuadratureEncoderEncodingType encodingType, int32_t* status) {
  wpi::hal::init::CheckInit();

  if (!IsValidChannelPair(aChannel, bChannel)) {
    *status = MakeError(
        HAL_PARAMETER_OUT_OF_RANGE,
        "Quadrature encoder channels must be paired as 0/1, 2/3, or 4/5 with "
        "the lower channel as A");
    return HAL_INVALID_HANDLE;
  }
  if (!IsValidEncodingType(encodingType)) {
    *status =
        MakeError(HAL_PARAMETER_OUT_OF_RANGE, "Invalid encoder encoding type");
    return HAL_INVALID_HANDLE;
  }

  auto aResource = smartIoHandles->Allocate(
      aChannel, HAL_HandleEnum::QUADRATURE_ENCODER, "QuadratureEncoder");
  if (!aResource) {
    *status = aResource.error();
    return HAL_INVALID_HANDLE;
  }
  auto [aPortHandle, aPort] = *aResource;
  aPort->channel = aChannel;
  aPort->closeOnDestroy = false;

  auto bResource = smartIoHandles->Allocate(
      bChannel, HAL_HandleEnum::QUADRATURE_ENCODER, "QuadratureEncoder");
  if (!bResource) {
    *status = bResource.error();
    smartIoHandles->Free(aPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    return HAL_INVALID_HANDLE;
  }
  auto [bPortHandle, bPort] = *bResource;
  bPort->channel = bChannel;
  bPort->closeOnDestroy = false;

  auto encoderResource = quadratureEncoderHandles->Allocate(
      aChannel, HAL_HandleEnum::QUADRATURE_ENCODER, "QuadratureEncoder");
  if (!encoderResource) {
    *status = encoderResource.error();
    smartIoHandles->Free(bPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    smartIoHandles->Free(aPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    return HAL_INVALID_HANDLE;
  }

  auto [handle, encoder] = *encoderResource;
  encoder->handle = handle;
  encoder->aPortHandle = aPortHandle;
  encoder->bPortHandle = bPortHandle;
  encoder->aPort = aPort;
  encoder->bPort = bPort;
  encoder->encodingType = encodingType;
  encoder->reverseDirection = reverseDirection;

  *status = aPort->InitializeMode(MRC_SmartIOMode::MRC_SmartIOMode_Quadrature);
  if (*status != 0) {
    encoder->aPort.reset();
    encoder->bPort.reset();
    quadratureEncoderHandles->Free(handle, HAL_HandleEnum::QUADRATURE_ENCODER);
    smartIoHandles->Free(bPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    smartIoHandles->Free(aPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    return HAL_INVALID_HANDLE;
  }
  aPort->closeOnDestroy = true;

  int32_t count = 0;
  *status = aPort->GetQuadrature(&count);
  if (*status != 0) {
    encoder->aPort.reset();
    encoder->bPort.reset();
    quadratureEncoderHandles->Free(handle, HAL_HandleEnum::QUADRATURE_ENCODER);
    smartIoHandles->Free(bPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    smartIoHandles->Free(aPortHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
    return HAL_INVALID_HANDLE;
  }
  encoder->lastRawCount = count;
  encoder->hasLastCount = true;

  return handle;
}

void HAL_FreeQuadratureEncoder(HAL_QuadratureEncoderHandle encoderHandle) {
  auto encoder = quadratureEncoderHandles->Get(
      encoderHandle, HAL_HandleEnum::QUADRATURE_ENCODER);
  if (encoder == nullptr) {
    return;
  }
  ReleaseQuadratureEncoderPorts(encoder);
}

void HAL_SetQuadratureEncoderSimDevice(HAL_QuadratureEncoderHandle handle,
                                       HAL_SimDeviceHandle device) {}

int32_t HAL_GetQuadratureEncoder(HAL_QuadratureEncoderHandle encoderHandle,
                                 int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  int32_t rawCount = ReadRawCount(*encoder, status);
  return GetScaledCount(*encoder, rawCount);
}

int32_t HAL_GetQuadratureEncoderRaw(HAL_QuadratureEncoderHandle encoderHandle,
                                    int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  return ReadRawCount(*encoder, status);
}

int32_t HAL_GetQuadratureEncoderEncodingScale(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  *status = 0;
  return EncodingScaleFactor(*encoder);
}

void HAL_ResetQuadratureEncoder(HAL_QuadratureEncoderHandle encoderHandle,
                                int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return;
  }

  int32_t count = 0;
  *status = encoder->aPort->GetQuadrature(&count);
  if (*status != 0) {
    return;
  }
  encoder->resetCount = count;
  encoder->lastRawCount = count;
  encoder->hasLastCount = true;
}

HAL_Bool HAL_GetQuadratureEncoderStopped(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return false;
  }

  int32_t rate = 0;
  *status = encoder->aPort->GetQuadratureRate(&rate);
  if (*status != 0) {
    return false;
  }
  return rate == 0;
}

HAL_Bool HAL_GetQuadratureEncoderDirection(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return false;
  }

  int32_t unused = ReadRawCount(*encoder, status);
  (void)unused;
  if (*status != 0) {
    return false;
  }
  return encoder->direction;
}

double HAL_GetQuadratureEncoderDistance(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  int32_t rawCount = ReadRawCount(*encoder, status);
  if (*status != 0) {
    return 0;
  }
  return static_cast<double>(GetScaledCount(*encoder, rawCount)) *
         encoder->distancePerPulse;
}

double HAL_GetQuadratureEncoderRate(HAL_QuadratureEncoderHandle encoderHandle,
                                    int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  int32_t rate = 0;
  *status = encoder->aPort->GetQuadratureRate(&rate);
  if (*status != 0) {
    return 0;
  }

  double scaledRate = static_cast<double>(rate) *
                      DecodingScaleFactor(*encoder) * encoder->distancePerPulse;
  return encoder->reverseDirection ? -scaledRate : scaledRate;
}

void HAL_SetQuadratureEncoderRateWindow(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t windowMilliseconds,
    int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return;
  }

  *status = encoder->aPort->SetRateWindow(windowMilliseconds);
}

void HAL_SetQuadratureEncoderDistancePerPulse(
    HAL_QuadratureEncoderHandle encoderHandle, double distancePerPulse,
    int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return;
  }
  if (distancePerPulse == 0.0) {
    *status =
        MakeError(HAL_PARAMETER_OUT_OF_RANGE, "distancePerPulse must not be 0");
    return;
  }

  encoder->distancePerPulse = distancePerPulse;
  *status = 0;
}

void HAL_SetQuadratureEncoderReverseDirection(
    HAL_QuadratureEncoderHandle encoderHandle, HAL_Bool reverseDirection,
    int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return;
  }

  if (encoder->hasDirection && encoder->reverseDirection != reverseDirection) {
    encoder->direction = !encoder->direction;
  }
  encoder->reverseDirection = reverseDirection;
  *status = 0;
}

double HAL_GetQuadratureEncoderDecodingScaleFactor(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  *status = 0;
  return DecodingScaleFactor(*encoder);
}

double HAL_GetQuadratureEncoderDistancePerPulse(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  *status = 0;
  return encoder->distancePerPulse;
}

HAL_QuadratureEncoderEncodingType HAL_GetQuadratureEncoderEncodingType(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return HAL_QUADRATURE_ENCODER_4X_ENCODING;
  }

  *status = 0;
  return encoder->encodingType;
}

int32_t HAL_GetQuadratureEncoderFPGAIndex(
    HAL_QuadratureEncoderHandle encoderHandle, int32_t* status) {
  auto encoder = GetQuadratureEncoder(encoderHandle, status);
  if (encoder == nullptr) {
    return 0;
  }

  *status = 0;
  return getHandleIndex(encoder->aPortHandle) / 2;
}
}  // extern "C"
