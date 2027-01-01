// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#ifdef __cplusplus
#include <cstddef>
#else
#include <stddef.h>
#endif

#include "wpi/hal/Types.h"
#include "wpi/util/string.h"

/**
 * @defgroup hal_capi WPILib HAL API
 * Hardware Abstraction Layer (HAL) to hardware or simulator
 * @{
 */

/**
 * Runtime type.
 */
HAL_ENUM(HAL_RuntimeType) {
  /** Systemcore runtime */
  HAL_RUNTIME_SYSTEMCORE,
  /** Simulation runtime */
  HAL_RUNTIME_SIMULATION
};

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Gets the last error set on this thread, or the message for the status code.
 *
 * If passed HAL_USE_LAST_ERROR, the last error set on the thread will be
 * returned.
 *
 * @param[out] status the status code, set to the error status code if input is
 *               HAL_USE_LAST_ERROR
 * @return the error message for the code. This does not need to be freed,
 *               but can be overwritten by another hal call on the same thread.
 */
const char* HAL_GetLastError(HAL_Status* status);

/**
 * Gets the error message for a specific status code.
 *
 * @param code the status code
 * @return the error message for the code. This does not need to be freed.
 */
const char* HAL_GetErrorMessage(int32_t code);

/**
 * Returns the Systemcore serial number.
 *
 * @param[out] serialNumber The Systemcore serial number. Free with
 * WPI_FreeString
 */
void HAL_GetSerialNumber(struct WPI_String* serialNumber);

/**
 * Returns the team number configured for the robot controller.
 * @return team number, or 0 if not found.
 */
int32_t HAL_GetTeamNumber(void);

/**
 * Returns the runtime type of the HAL.
 *
 * @return HAL Runtime Type
 */
HAL_RuntimeType HAL_GetRuntimeType(void);

/**
 * Gets if the system outputs are currently active.
 *
 * @param[out] status the error code, or 0 for success
 * @return true if the system outputs are active, false if disabled
 */
HAL_Bool HAL_GetSystemActive(int32_t* status);

/**
 * Gets if the system is in a browned out state.
 *
 * @param[out] status the error code, or 0 for success
 * @return true if the system is in a low voltage brown out, false otherwise
 */
HAL_Bool HAL_GetBrownedOut(int32_t* status);

/**
 * Gets the number of times the system has been disabled due to communication
 * errors with the Driver Station.
 *
 * On Systemcore the count is kept by the communication daemon, so it persists
 * across robot program restarts.
 *
 * @param[out] status the error code, or 0 for success
 * @return number of disables due to communication errors.
 */
int32_t HAL_GetCommsDisableCount(int32_t* status);

/**
 * Gets the number of times the system has entered a brownout.
 *
 * @param[out] status the error code, or 0 for success
 * @return the number of brownouts
 */
int32_t HAL_GetBrownoutCount(int32_t* status);

/**
 * Gets the current CPU utilization.
 *
 * @param[out] status the error code, or 0 for success
 * @return the CPU utilization as a percentage (0-100)
 */
double HAL_GetCPUUtilization(int32_t* status);

/**
 * Gets the amount of RAM currently available.
 *
 * @param[out] status the error code, or 0 for success
 * @return the available RAM in bytes
 */
int64_t HAL_GetRAMAvailable(int32_t* status);

/**
 * Gets the amount of storage currently available.
 *
 * @param[out] status the error code, or 0 for success
 * @return the available storage in bytes
 */
int64_t HAL_GetStorageAvailable(int32_t* status);

/**
 * Reads the nanosecond-resolution monotonic timer.
 *
 * @return The current monotonic time in nanoseconds.
 */
int64_t HAL_GetMonotonicTime(void);

/**
 * Gets if the system time is valid.
 *
 * @param[out] status the error code, or 0 for success
 * @return True if the system time is valid, false otherwise
 */
HAL_Bool HAL_GetSystemTimeValid(int32_t* status);

/**
 * Call this to start up HAL. This is required for robot programs.
 *
 * This must be called before any other HAL functions. Failure to do so will
 * result in undefined behavior, and likely segmentation faults. This means that
 * any statically initialized variables in a program MUST call this function in
 * their constructors if they want to use other HAL calls.
 *
 * @return true if initialization was successful, otherwise false.
 */
HAL_Bool HAL_Initialize(void);

/**
 * Call this to shut down HAL.
 *
 * This must be called at termination of the robot program to avoid potential
 * segmentation faults with simulation extensions at exit.
 *
 * Call before native static teardown begins. Calls during or after native
 * static teardown are unsupported.
 *
 * Runs shutdown callbacks on the calling thread in reverse registration order.
 * Each registration is consumed before any callbacks run. Callbacks registered
 * during shutdown are deferred until the next call. Do not call concurrently.
 */
void HAL_Shutdown(void);

/**
 * Registers a function to be called once by the next HAL_Shutdown(). This is
 * available on all runtimes, including hardware and simulation.
 *
 * Callbacks run only when HAL_Shutdown() is called. Java robot programs on
 * Systemcore skip this call during normal exit.
 *
 * The callback and its parameter data must remain valid until invoked. The
 * callback must not throw exceptions.
 *
 * @param param parameter data to pass to callback function
 * @param func callback function
 */
void HAL_OnShutdown(void* param, void (*func)(void*));

/**
 * Calls registered SimPeriodic "before" callbacks (only in simulation mode).
 * This should be called prior to user code periodic simulation functions.
 */
void HAL_SimPeriodicBefore(void);

/**
 * Calls registered SimPeriodic "after" callbacks (only in simulation mode).
 * This should be called after user code periodic simulation functions.
 */
void HAL_SimPeriodicAfter(void);

#ifdef __cplusplus
}  // extern "C"
#endif
/** @} */
