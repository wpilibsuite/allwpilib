// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/hal/Value.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Simulation notifications run synchronously on the updating thread. Multiple
 * threads can invoke a listener concurrently. Copy any data needed after the
 * call. Cancel the registration before freeing param. If canceling inside
 * the callback, keep param alive until the callback returns.
 */
typedef void (*HAL_NotifyCallback)(const char* name, void* param,
                                   const struct HAL_Value* value);

typedef void (*HAL_BufferCallback)(const char* name, void* param,
                                   unsigned char* buffer, unsigned int count);

typedef void (*HAL_ConstBufferCallback)(const char* name, void* param,
                                        const unsigned char* buffer,
                                        unsigned int count);

#ifdef __cplusplus
}  // extern "C"
#endif
