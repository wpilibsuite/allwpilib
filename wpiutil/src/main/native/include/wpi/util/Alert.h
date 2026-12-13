// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include "wpi/util/AlertReader.h"
#include "wpi/util/Handle.h"
#include "wpi/util/string.h"

typedef WPI_Handle WPI_AlertHandle;  // NOLINT(modernize-use-using)
#define WPI_ALERT_ALREADY_ALLOCATED -2
#define WPI_ALERT_HANDLE_TYPE 23

#ifdef __cplusplus
extern "C" {
#endif

/** Represents an alert's level of urgency. */
enum WPI_AlertLevel {
  /**
   * High priority alert - displayed first with a red "X" symbol. Use this type
   * for problems which will seriously affect the robot's functionality and thus
   * require immediate attention.
   */
  WPI_ALERT_HIGH = 0,

  /**
   * Medium priority alert - displayed second with a yellow "!" symbol. Use this
   * type for problems which could affect the robot's functionality but do not
   * necessarily require immediate attention.
   */
  WPI_ALERT_MEDIUM = 1,

  /**
   * Low priority alert - displayed last with a blue "i" symbol. Use this type
   * for problems which are unlikely to affect the robot's functionality, or any
   * other alerts which do not fall under the other categories.
   */
  WPI_ALERT_LOW = 2,
};

/** Information about an alert. */
struct WPI_AlertInfo {
  struct WPI_String group;
  struct WPI_String id;
  struct WPI_String text;
  int64_t activeStartTime;  // 0 if not active
  int32_t level;            // WPI_AlertLevel
};

struct WPI_AlertBackend {
  int32_t (*createAlert)(const struct WPI_String* group,
                         const struct WPI_String* id,
                         const struct WPI_String* text, int32_t level,
                         WPI_AlertHandle* handle);
  void (*destroyAlert)(WPI_AlertHandle alertHandle);
  int32_t (*setAlertActive)(WPI_AlertHandle alertHandle, int32_t active);
  int32_t (*isAlertActive)(WPI_AlertHandle alertHandle, int32_t* active);
  int32_t (*setAlertText)(WPI_AlertHandle alertHandle,
                          const struct WPI_String* text);
  int32_t (*getAlertText)(WPI_AlertHandle alertHandle, struct WPI_String* text);
  int32_t (*getAlertLevel)(WPI_AlertHandle alertHandle, int32_t* level);
  int32_t (*getNumAlerts)(void);
  int32_t (*getAlerts)(struct WPI_AlertInfo* arr, int32_t length);
  void (*freeAlerts)(struct WPI_AlertInfo* arr, int32_t length);
  void (*resetAlertData)(void);
  /** Create an independent backend cursor. All three callbacks are required. */
  int32_t (*createAlertReader)(size_t capacity, void** reader);
  /** Destroy the backend cursor; caller excludes concurrent operations. */
  void (*destroyAlertReader)(void* reader);
  /**
   * Read using WPI_ReadAlertEvents semantics. Allocate strings with WPI string
   * allocation and the event array with malloc, for WPI_FreeAlertEvents.
   */
  int32_t (*readAlertEvents)(void* reader, struct WPI_AlertEvents* result);
  /** Import an activation timestamp in the backend's local nanosecond clock. */
  int32_t (*setAlertActiveTime)(WPI_AlertHandle alertHandle, int64_t timestamp);
};

/**
 * Creates an alert.
 *
 * @param group Group identifier
 * @param id Alert identifier. This must be unique within the group and level.
 * @param text Text to be displayed when the alert is active
 * @param level Alert urgency level (WPI_AlertLevel)
 * @param[out] handle the new alert. If an alert with the same group and id
 * already exists, this function will return an error status.
 * @return Error status. 0 on success.
 */
int32_t WPI_CreateAlert(const struct WPI_String* group,
                        const struct WPI_String* id,
                        const struct WPI_String* text, int32_t level,
                        WPI_AlertHandle* handle);

/**
 * Destroys an alert.
 *
 * @param alertHandle the alert handle
 */
void WPI_DestroyAlert(WPI_AlertHandle alertHandle);

/**
 * Sets whether the alert should be displayed. This method can be
 * safely be called periodically.
 *
 * @param alertHandle the alert handle
 * @param active true to display the alert, false to hide it
 * @return Error status. 0 on success.
 */
int32_t WPI_SetAlertActive(WPI_AlertHandle alertHandle, int32_t active);

/**
 * Imports an alert activation time without sampling the current clock.
 *
 * Intended for bridges that have translated a remote activation time into the
 * local WPI monotonic nanosecond clock. Zero deactivates the alert; a positive
 * value replaces its activation time, including when already active. Ordinary
 * application code should use WPI_SetAlertActive instead.
 *
 * @param alertHandle owned alert handle
 * @param timestamp activation time in local nanoseconds, or zero
 * @return 0 on success, WPI_ALERT_ERROR for invalid timestamps/handles or a
 * backend without timestamp import support
 */
int32_t WPI_SetAlertActiveTime(WPI_AlertHandle alertHandle, int64_t timestamp);

/**
 * Checks if an alert is active.
 *
 * @param alertHandle the alert handle
 * @param[out] active true if the alert is active, false otherwise
 * @return Error status. 0 on success.
 */
int32_t WPI_IsAlertActive(WPI_AlertHandle alertHandle, int32_t* active);

/**
 * Updates the text of an alert. Use this method to dynamically change the
 * displayed alert, such as including more details about the detected problem.
 *
 * @param alertHandle the alert handle
 * @param text new text to be displayed when the alert is active
 * @return Error status. 0 on success.
 */
int32_t WPI_SetAlertText(WPI_AlertHandle alertHandle,
                         const struct WPI_String* text);

/**
 * Gets the text of an alert.
 *
 * @param alertHandle the alert handle
 * @param text pointer to a WPI_String to be filled with the current text
 * @return Error status. 0 on success.
 */
int32_t WPI_GetAlertText(WPI_AlertHandle alertHandle, struct WPI_String* text);

/**
 * Gets the level of an alert.
 *
 * @param alertHandle the alert handle
 * @param[out] level pointer to an int32_t to be filled with the alert's urgency
 * level (WPI_AlertLevel)
 * @return Error status. 0 on success.
 */
int32_t WPI_GetAlertLevel(WPI_AlertHandle alertHandle, int32_t* level);

/**
 * Gets the number of observed system alerts, including inactive alerts.
 * Observation does not confer ownership. Note: this is not guaranteed to be
 * consistent with the number of alerts returned by WPI_GetAlerts, so the
 * latter's return value and the supplied capacity should be used to determine
 * how many alerts were actually filled in.
 *
 * @return Number of observed alerts, WPI_ALERT_NO_VALUE if unavailable or
 * synchronizing, or WPI_ALERT_ERROR on failure. Zero means synchronized and
 * empty.
 */
int32_t WPI_GetNumAlerts(void);

/**
 * Gets a snapshot of observed system alerts, including externally owned alerts.
 * Observation does not confer ownership. Missing text or active fields appear
 * as empty or zero; use an alert reader to distinguish missing fields.
 *
 * @param arr array of information to be filled
 * @param length length of arr
 * @return Number of alerts; note: may be larger or smaller than passed-in
 * length. The number of elements filled in arr is the lesser of this return
 * value and length. WPI_ALERT_NO_VALUE means unavailable or synchronizing;
 * WPI_ALERT_ERROR means failure. Negative results initialize no array elements.
 */
int32_t WPI_GetAlerts(struct WPI_AlertInfo* arr, int32_t length);

/**
 * Frees an array of alert information returned by WPI_GetAlerts.
 *
 * @param arr array to free
 * @param length number of initialized alerts in arr; this must be no larger
 * than the capacity passed to WPI_GetAlerts. If WPI_GetAlerts returned a value
 * larger than that capacity, pass the capacity instead.
 */
void WPI_FreeAlerts(struct WPI_AlertInfo* arr, int32_t length);

/**
 * Destroys alerts owned by the alert backend. Independent observation readers
 * remain valid and observe these removals; externally owned alerts are
 * retained.
 */
void WPI_ResetAlertData(void);

/**
 * Sets the alert backend. Existing readers remain bound to their original
 * backend. Backends and their callbacks must outlive all operations using them.
 *
 * @param backend pointer to the alert backend
 */
void WPI_SetAlertBackend(const struct WPI_AlertBackend* backend);

/**
 * Gets the alert backend.
 *
 * @return pointer to the alert backend
 */
const struct WPI_AlertBackend* WPI_GetAlertBackend(void);

#ifdef __cplusplus
}  // extern "C"
#endif
