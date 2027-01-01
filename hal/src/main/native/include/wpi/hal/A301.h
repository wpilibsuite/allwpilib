// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include "wpi/hal/Types.h"

/**
 * @defgroup hal_a301 FIRST A301 Motor Controller Functions
 * @ingroup hal_capi
 *
 * For configuration requests that expect a reply, the driver discards
 * unread replies before sending and uses the latest available response.
 * Systemcore stores one unread frame per bus and CAN ID. A newer frame
 * can overwrite an earlier reply. A301 has no transaction IDs, so a
 * delayed reply received after the next request can be indistinguishable
 * from that request's response.
 * @{
 */

/** Minimum device ID accepted by an A301. */
#define HAL_A301_MIN_DEVICE_ID 0

/** Maximum device ID accepted by an A301. */
#define HAL_A301_MAX_DEVICE_ID 62

/** The factory-default A301 device ID. */
#define HAL_A301_DEFAULT_DEVICE_ID 3

/** A301 periodic status frames. */
HAL_ENUM(HAL_A301PeriodicFrame) {
  /** Applied output, voltage, current, temperature, and controller state. */
  HAL_A301_STATUS_0 = 0,
  /** Fault and warning state. */
  HAL_A301_STATUS_1 = 1,
  /** Relative encoder position and velocity. */
  HAL_A301_STATUS_2 = 2,
  /** Absolute encoder position. */
  HAL_A301_STATUS_3 = 3,
};

/** A301 gearbox speed variants. */
HAL_ENUM(HAL_A301GearboxRPM) {
  /** The gearbox speed is unknown. */
  HAL_A301_GEARBOX_RPM_UNKNOWN = 0,
  /** 200 RPM gearbox. */
  HAL_A301_GEARBOX_RPM_200 = 1,
  /** 500 RPM gearbox. */
  HAL_A301_GEARBOX_RPM_500 = 2,
  /** 1500 RPM gearbox. */
  HAL_A301_GEARBOX_RPM_1500 = 3,
  /** 5000 RPM gearbox. */
  HAL_A301_GEARBOX_RPM_5000 = 4,
};

/** A301 idle modes. */
HAL_ENUM(HAL_A301IdleMode) {
  /** Allow the motor to coast. */
  HAL_A301_IDLE_MODE_COAST = 0,
  /** Actively brake the motor. */
  HAL_A301_IDLE_MODE_BRAKE = 1,
};

/** A301 closed-loop control types. */
HAL_ENUM(HAL_A301ControlType) {
  /** Duty-cycle control. */
  HAL_A301_CONTROL_TYPE_DUTY_CYCLE = 0,
  /** Velocity control. */
  HAL_A301_CONTROL_TYPE_VELOCITY = 1,
  /** Voltage in volts, encoded on the duty-cycle frame relative to 12 V. */
  HAL_A301_CONTROL_TYPE_VOLTAGE = 2,
  /** Relative-position control. */
  HAL_A301_CONTROL_TYPE_RELATIVE_POSITION = 3,
  /** Absolute-position control. */
  HAL_A301_CONTROL_TYPE_ABSOLUTE_POSITION = 4,
  /** Motor-current control. */
  HAL_A301_CONTROL_TYPE_CURRENT = 5,
};

/** A301 firmware version information. */
struct HAL_A301FirmwareVersion {
  uint8_t major;
  uint8_t minor;
  uint16_t patch;
  uint8_t prerelease;
  uint8_t hardwareRevision;
  uint32_t raw;
};

/** A301 periodic status frame 0. */
struct HAL_A301PeriodicStatus0 {
  double appliedOutput;
  double voltage;
  double current;
  int32_t motorTemperature;
  HAL_Bool primaryHeartbeatLock;
  HAL_A301GearboxRPM gearboxRPM;
  int64_t timestamp;
};

/** A301 periodic status frame 1. */
struct HAL_A301PeriodicStatus1 {
  HAL_Bool otherFault;
  HAL_Bool motorTypeFault;
  HAL_Bool sensorFault;
  HAL_Bool canFault;
  HAL_Bool temperatureFault;
  HAL_Bool drvFault;
  HAL_Bool escEepromFault;
  HAL_Bool firmwareFault;
  HAL_Bool motorStartupFault;

  HAL_Bool brownoutWarning;
  HAL_Bool overcurrentWarning;
  HAL_Bool escEepromWarning;
  HAL_Bool extEepromWarning;
  HAL_Bool sensorWarning;
  HAL_Bool stallWarning;
  HAL_Bool hasResetWarning;
  HAL_Bool otherWarning;
  HAL_Bool overvoltageWarning;
  HAL_Bool motorLoopSpeedWarning;

  HAL_Bool otherStickyFault;
  HAL_Bool motorTypeStickyFault;
  HAL_Bool sensorStickyFault;
  HAL_Bool canStickyFault;
  HAL_Bool temperatureStickyFault;
  HAL_Bool drvStickyFault;
  HAL_Bool escEepromStickyFault;
  HAL_Bool firmwareStickyFault;
  HAL_Bool motorStartupStickyFault;

  HAL_Bool brownoutStickyWarning;
  HAL_Bool overcurrentStickyWarning;
  HAL_Bool escEepromStickyWarning;
  HAL_Bool extEepromStickyWarning;
  HAL_Bool sensorStickyWarning;
  HAL_Bool stallStickyWarning;
  HAL_Bool hasResetStickyWarning;
  HAL_Bool otherStickyWarning;
  HAL_Bool overvoltageStickyWarning;
  HAL_Bool motorLoopSpeedStickyWarning;

  HAL_Bool isFollower;
  /** Four-bit counter for controller configuration changes. */
  uint8_t configGeneration;
  int64_t timestamp;
};

/** A301 periodic status frame 2. */
struct HAL_A301PeriodicStatus2 {
  double encoderVelocity;
  double relativeEncoderPosition;
  int64_t timestamp;
};

/** A301 periodic status frame 3. */
struct HAL_A301PeriodicStatus3 {
  double absoluteEncoderPosition;
  int64_t timestamp;
};

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Detects an A301 device ID from any of its four periodic status frames.
 * Detection requires at least one frame to be enabled.
 *
 * @param busId the CAN bus ID
 * @param status error status variable; 0 on success
 * @return the detected device ID, or -1 on failure
 */
int32_t HAL_DetectA301DeviceId(int32_t busId, int32_t* status);

/**
 * Initializes an A301.
 *
 * On Motioncore CAN buses (IDs 5 and above), the detected ID is used when
 * available. If all status frames are disabled, the requested ID is used.
 *
 * Attempts to start a repeating zero-output command and queries all four
 * status periods on every open. Unanswered queries use the default period
 * until the next successful period read or write.
 *
 * By default, simulation stores idle mode, inversion, continuous input,
 * absolute encoder range offset and status periods locally. Both resets
 * preserve the simulated CAN ID. A safe reset also preserves idle mode.
 * For CAN-backed simulation, call HALSIM_SetSimDeviceEnabled("A301", false)
 * before opening the controller.
 *
 * @param busId the CAN bus ID
 * @param deviceId the requested device ID
 * @param allocationLocation allocation stack trace
 * @param status On a valid handle, a nonzero status is a warning from the
 *               initial zero-output command, even if the code is negative.
 *               On an invalid handle, it identifies the initialization error.
 * @return the created A301 handle, or HAL_INVALID_HANDLE on failure
 */
HAL_A301Handle HAL_InitializeA301(int32_t busId, int32_t deviceId,
                                  const char* allocationLocation,
                                  int32_t* status);

/**
 * Frees an A301 handle and stops its repeating control transmissions.
 * The controller can continue broadcasting status and replying to earlier
 * requests after the handle is closed.
 *
 * @param handle A301 handle
 */
void HAL_FreeA301(HAL_A301Handle handle);

/**
 * Returns whether an A301 device ID is valid.
 *
 * @param deviceId device ID to validate
 * @return true when the device ID is valid
 */
HAL_Bool HAL_CheckA301DeviceId(int32_t deviceId);

/**
 * Gets the CAN bus ID associated with a handle.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return CAN bus ID
 */
int32_t HAL_GetA301BusId(HAL_A301Handle handle, int32_t* status);

/**
 * Gets the resolved device ID associated with a handle.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return resolved device ID
 */
int32_t HAL_GetA301DeviceId(HAL_A301Handle handle, int32_t* status);

/**
 * Checks for a recent, valid sample from any enabled periodic status frame.
 * Uses the same freshness timeout as each frame's telemetry reads. Sends no
 * CAN requests and returns false if all status frames are disabled.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 for a valid handle
 * @return true if at least one enabled frame is fresh
 */
HAL_Bool HAL_IsA301Connected(HAL_A301Handle handle, int32_t* status);

/**
 * Gets the A301 firmware version.
 *
 * @param handle A301 handle
 * @param version output firmware version
 * @param status error status variable; 0 on success
 */
void HAL_GetA301FirmwareVersion(HAL_A301Handle handle,
                                struct HAL_A301FirmwareVersion* version,
                                int32_t* status);

/**
 * Gets periodic status frame 0.
 *
 * @param handle A301 handle
 * @param frame output decoded status frame
 * @param status error status variable; 0 on success
 */
void HAL_GetA301PeriodicStatus0(HAL_A301Handle handle,
                                struct HAL_A301PeriodicStatus0* frame,
                                int32_t* status);

/**
 * Gets periodic status frame 1.
 *
 * @param handle A301 handle
 * @param frame output decoded status frame
 * @param status error status variable; 0 on success
 */
void HAL_GetA301PeriodicStatus1(HAL_A301Handle handle,
                                struct HAL_A301PeriodicStatus1* frame,
                                int32_t* status);

/**
 * Gets periodic status frame 2.
 *
 * @param handle A301 handle
 * @param frame output decoded status frame
 * @param status error status variable; 0 on success
 */
void HAL_GetA301PeriodicStatus2(HAL_A301Handle handle,
                                struct HAL_A301PeriodicStatus2* frame,
                                int32_t* status);

/**
 * Gets periodic status frame 3.
 *
 * @param handle A301 handle
 * @param frame output decoded status frame
 * @param status error status variable; 0 on success
 */
void HAL_GetA301PeriodicStatus3(HAL_A301Handle handle,
                                struct HAL_A301PeriodicStatus3* frame,
                                int32_t* status);

/**
 * Sets the relative encoder position in rotations.
 *
 * @param handle A301 handle
 * @param position position in motor rotations
 * @param status error status variable; 0 on success
 */
void HAL_SetA301RelativeEncoderPosition(HAL_A301Handle handle, double position,
                                        int32_t* status);

/**
 * Sets the absolute encoder position in rotations.
 *
 * @param handle A301 handle
 * @param position position in rotations
 * @param status error status variable; 0 on success
 */
void HAL_SetA301AbsoluteEncoderPosition(HAL_A301Handle handle, double position,
                                        int32_t* status);

/**
 * Sets an A301 control setpoint.
 *
 * @param handle A301 handle
 * @param value requested control value
 * @param controlType controller control mode
 * @param positionSpeed approach speed for position controls, or zero for
 * maximum speed
 * @param status error status variable; 0 on success
 */
void HAL_SetA301Setpoint(HAL_A301Handle handle, double value,
                         HAL_A301ControlType controlType, double positionSpeed,
                         int32_t* status);

/**
 * Returns the last accepted duty cycle or voltage normalized to 12 V.
 * Other control modes leave this value unchanged.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return last accepted throttle, initially zero
 */
double HAL_GetA301Throttle(HAL_A301Handle handle, int32_t* status);

/**
 * Sets the A301 idle mode.
 *
 * @param handle A301 handle
 * @param idleMode idle mode
 * @param status error status variable; 0 on success
 */
void HAL_SetA301IdleMode(HAL_A301Handle handle, HAL_A301IdleMode idleMode,
                         int32_t* status);

/**
 * Gets the A301 idle mode.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return configured idle mode
 */
HAL_A301IdleMode HAL_GetA301IdleMode(HAL_A301Handle handle, int32_t* status);

/**
 * Enables or disables continuous input for absolute position control.
 *
 * @param handle A301 handle
 * @param enabled true to enable continuous input
 * @param status error status variable; 0 on success
 */
void HAL_SetA301AbsolutePositionContinuousInput(HAL_A301Handle handle,
                                                HAL_Bool enabled,
                                                int32_t* status);

/**
 * Gets whether absolute position continuous input is enabled.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return true when continuous input is enabled
 */
HAL_Bool HAL_GetA301AbsolutePositionContinuousInput(HAL_A301Handle handle,
                                                    int32_t* status);

/**
 * Sets the absolute encoder range offset in rotations.
 *
 * @param handle A301 handle
 * @param offset offset in rotations, from -0.5 to 0.5
 * @param status error status variable; 0 on success
 */
void HAL_SetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle, double offset,
                                           int32_t* status);

/**
 * Gets the absolute encoder range offset in rotations.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return range offset in rotations
 */
double HAL_GetA301AbsoluteEncoderRangeOffset(HAL_A301Handle handle,
                                             int32_t* status);

/**
 * Configures motor inversion on the A301. The controller also adjusts the
 * reported encoder position and velocity.
 *
 * @param handle A301 handle
 * @param inverted true to invert the output
 * @param status error status variable; 0 on success
 */
void HAL_SetA301Inverted(HAL_A301Handle handle, HAL_Bool inverted,
                         int32_t* status);

/**
 * Reads the motor inversion setting from the A301.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 * @return true when the output is inverted
 */
HAL_Bool HAL_GetA301Inverted(HAL_A301Handle handle, int32_t* status);

/**
 * Clears active and sticky faults and warnings.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 */
void HAL_ClearA301Faults(HAL_A301Handle handle, int32_t* status);

/**
 * Restores defaults except for the CAN ID, idle mode and Hall calibration.
 * The motor must be disabled and stopped.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 */
void HAL_ResetA301SafeParameters(HAL_A301Handle handle, int32_t* status);

/**
 * Restores all defaults including the CAN ID, preserving Hall calibration.
 * The motor must be disabled and stopped. If the CAN ID changes, free the
 * handle and reopen the device at its default ID.
 *
 * @param handle A301 handle
 * @param status error status variable; 0 on success
 */
void HAL_CompleteA301FactoryReset(HAL_A301Handle handle, int32_t* status);

/**
 * Sets an A301 periodic status frame period in milliseconds. A period of
 * zero disables the frame. Reads preserve the last sample and its timestamp
 * and report HAL_CAN_TIMEOUT for that sample until the frame is re-enabled
 * and a new valid packet arrives.
 *
 * If the controller acknowledges a different period, the driver reads it
 * back once. The readback must match the request or the latest acknowledged
 * period. Before accepting the readback, the driver checks for a newer
 * rejection. On failure, the previous status timeout is unchanged.
 *
 * @param handle A301 handle
 * @param frame periodic status frame
 * @param periodMs requested period in milliseconds, from 0 to 1000
 * @param status error status variable; 0 on success
 */
void HAL_SetA301StatusFramePeriod(HAL_A301Handle handle,
                                  HAL_A301PeriodicFrame frame, int32_t periodMs,
                                  int32_t* status);

/**
 * Gets an A301 periodic status frame period in milliseconds.
 *
 * @param handle A301 handle
 * @param frame periodic status frame
 * @param status error status variable; 0 on success
 * @return effective period in milliseconds
 */
int32_t HAL_GetA301StatusFramePeriod(HAL_A301Handle handle,
                                     HAL_A301PeriodicFrame frame,
                                     int32_t* status);

#ifdef __cplusplus
}  // extern "C"
#endif

/** @} */
