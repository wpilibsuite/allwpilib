// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/HAL.h"

#include <dlfcn.h>
#include <signal.h>  // linux for kill
#include <sys/prctl.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "CANInternal.hpp"
#include "HALInitializer.hpp"
#include "HALInternal.hpp"
#include "SystemServerInternal.hpp"
#include "mrclib/MrcString.hpp"
#include "mrclib/Systemcore.h"
#include "wpi/hal/CAN.h"
#include "wpi/hal/Errors.h"
#include "wpi/util/MemoryBuffer.hpp"
#include "wpi/util/StringExtras.hpp"
#include "wpi/util/mutex.hpp"
#include "wpi/util/timestamp.hpp"

using namespace wpi::hal;

static int64_t dsStartTime;

// -1 means the team number has not been successfully read from mrclib yet.
static int32_t teamNumber = -1;

using namespace wpi::hal;

namespace wpi::hal {
void InitializeDriverStation();
void WaitForInitialPacket();
namespace init {
void InitializeHAL() {
  InitializeCTREPCM();
  InitializeREVPH();
  InitializeAddressableLED();
  InitializeAnalogInput();
  InitializeCAN();
  // ResetGlobalHandles visits tables in registration order. A301 registers
  // its cleanup callbacks before CAN stops the repeating frames.
  InitializeA301();
  InitializeCANAPI();
  InitializeCounter();
  InitializeDIO();
  InitializeDutyCycle();
  InitializeQuadratureEncoder();
  InitializeI2C();
  InitializeIMU();
  InitializeMain();
  InitializeNotifier();
  InitializeCTREPDP();
  InitializeREVPDH();
  InitializePorts();
  InitializePower();
  InitializePWM();
  InitializeSerialPort();
  InitializeSmartIo();
  InitializeThreads();
}
}  // namespace init

int64_t GetDSInitializeTime() {
  return dsStartTime;
}

}  // namespace wpi::hal

namespace {
std::string ReadSerialNumber(void) {
  constexpr std::string_view serialNumberPath =
      "/sys/firmware/devicetree/base/serial-number";
  constexpr size_t maxSerialNumberLength = 16;

  auto fileBuffer = wpi::util::MemoryBuffer::GetFile(serialNumberPath);
  if (!fileBuffer) {
    return {};
  }

  const auto chars = (*fileBuffer)->GetCharBuffer();
  std::string_view sv{chars.data(),
                      std::min(chars.size(), maxSerialNumberLength)};
  sv = sv.substr(0, sv.find('\0'));
  return std::string{sv};
}
}  // namespace

extern "C" {

const char* HAL_GetErrorMessage(int32_t code) {
  switch (code) {
    case 0:
      return "";
    case HAL_VOLTAGE_OUT_OF_RANGE:
      return HAL_VOLTAGE_OUT_OF_RANGE_MESSAGE;
    case HAL_INCOMPATIBLE_STATE:
      return HAL_INCOMPATIBLE_STATE_MESSAGE;
    case HAL_NO_AVAILABLE_RESOURCES:
      return HAL_NO_AVAILABLE_RESOURCES_MESSAGE;
    case HAL_RESOURCE_IS_ALLOCATED:
      return HAL_RESOURCE_IS_ALLOCATED_MESSAGE;
    case HAL_RESOURCE_OUT_OF_RANGE:
      return HAL_RESOURCE_OUT_OF_RANGE_MESSAGE;
    case HAL_HANDLE_ERROR:
      return HAL_HANDLE_ERROR_MESSAGE;
    case HAL_NULL_PARAMETER:
      return HAL_NULL_PARAMETER_MESSAGE;
    case HAL_PARAMETER_OUT_OF_RANGE:
      return HAL_PARAMETER_OUT_OF_RANGE_MESSAGE;
    case HAL_COUNTER_NOT_SUPPORTED:
      return HAL_COUNTER_NOT_SUPPORTED_MESSAGE;
    case HAL_ERR_CANSessionMux_InvalidBuffer:
      return HAL_ERR_CANSessionMux_InvalidBuffer_MESSAGE;
    case HAL_ERR_CANSessionMux_MessageNotFound:
      return HAL_ERR_CANSessionMux_MessageNotFound_MESSAGE;
    case HAL_WARN_CANSessionMux_NoToken:
      return HAL_WARN_CANSessionMux_NoToken_MESSAGE;
    case HAL_ERR_CANSessionMux_NotAllowed:
      return HAL_ERR_CANSessionMux_NotAllowed_MESSAGE;
    case HAL_ERR_CANSessionMux_NotInitialized:
      return HAL_ERR_CANSessionMux_NotInitialized_MESSAGE;
    case HAL_WARN_CANSessionMux_TxQueueFull:
      return HAL_WARN_CANSessionMux_TxQueueFull_MESSAGE;
    case HAL_WARN_CANSessionMux_SocketBufferFull:
      return HAL_WARN_CANSessionMux_SocketBufferFull_MESSAGE;
    case HAL_SERIAL_PORT_NOT_FOUND:
      return HAL_SERIAL_PORT_NOT_FOUND_MESSAGE;
    case HAL_THREAD_PRIORITY_ERROR:
      return HAL_THREAD_PRIORITY_ERROR_MESSAGE;
    case HAL_THREAD_PRIORITY_RANGE_ERROR:
      return HAL_THREAD_PRIORITY_RANGE_ERROR_MESSAGE;
    case HAL_SERIAL_PORT_OPEN_ERROR:
      return HAL_SERIAL_PORT_OPEN_ERROR_MESSAGE;
    case HAL_SERIAL_PORT_ERROR:
      return HAL_SERIAL_PORT_ERROR_MESSAGE;
    case HAL_CAN_TIMEOUT:
      return HAL_CAN_TIMEOUT_MESSAGE;
    case HAL_CAN_BUFFER_OVERRUN:
      return HAL_CAN_BUFFER_OVERRUN_MESSAGE;
    case HAL_USE_LAST_ERROR:
      return HAL_USE_LAST_ERROR_MESSAGE;
    default:
      return "Unknown error status";
  }
}

static HAL_RuntimeType runtimeType = HAL_RUNTIME_SYSTEMCORE;

HAL_RuntimeType HAL_GetRuntimeType(void) {
  return runtimeType;
}

void HAL_GetSerialNumber(struct WPI_String* serialNumber) {
  static const std::string serialNumberCache = ReadSerialNumber();
  auto write = WPI_AllocateString(serialNumber, serialNumberCache.length());
  serialNumberCache.copy(write, serialNumberCache.length());
}

int32_t HAL_GetTeamNumber(void) {
  if (teamNumber != -1) {
    return teamNumber;
  }

  MRC_String mrcTeamNumber;
  MRC_Status mrcStatus = MRC_Systemcore_GetTeamNumber(&mrcTeamNumber);
  if (mrcStatus != MRC_STATUS_SUCCESS) {
    // The team number has not been published yet. Don't cache the failure, so
    // a later call can pick it up once it becomes available.
    return 0;
  }

  teamNumber = wpi::util::parse_integer<int32_t>(
                   mrclib::to_string_view(&mrcTeamNumber), 10)
                   .value_or(0);
  MRC_FreeString(&mrcTeamNumber);

  return teamNumber;
}

int64_t HAL_GetMonotonicTime(void) {
  wpi::hal::init::CheckInit();
  return wpi::util::NowDefault();
}

HAL_Bool HAL_GetSystemActive(int32_t* status) {
  wpi::hal::init::CheckInit();
  // The robot daemon clears the watchdog when the robot is disabled,
  // e-stopped, browned out, or loses driver station comms. Before any control
  // data arrives, the outputs are inactive.
  MRC_Bool watchdogActive = false;
  MRC_Status mrcStatus = MRC_Systemcore_GetWatchdogActive(&watchdogActive);
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return false;
  }
  *status = HAL_SUCCESS;
  return watchdogActive;
}

HAL_Bool HAL_GetBrownedOut(int32_t* status) {
  wpi::hal::init::CheckInit();
  MRC_Bool brownedOut = false;
  MRC_Status mrcStatus = MRC_Systemcore_GetBrownedOut(&brownedOut);
  if (mrcStatus != MRC_STATUS_SUCCESS) {
    *status = HAL_INCOMPATIBLE_STATE;
    return false;
  }
  *status = HAL_SUCCESS;
  return brownedOut;
}

int32_t HAL_GetCommsDisableCount(int32_t* status) {
  wpi::hal::init::CheckInit();
  int32_t count = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetCommsDisableCount(&count);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return count;
}

int32_t HAL_GetBrownoutCount(int32_t* status) {
  wpi::hal::init::CheckInit();
  MRC_IOFaults faults{};
  MRC_Status mrcStatus = MRC_Systemcore_GetIOFaults(&faults);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return faults.brownoutCount;
}

double HAL_GetCPUUtilization(int32_t* status) {
  wpi::hal::init::CheckInit();
  double utilization = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetCPUUtilization(&utilization);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return utilization;
}

int64_t HAL_GetRAMAvailable(int32_t* status) {
  wpi::hal::init::CheckInit();
  int64_t bytes = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetRAMAvailable(&bytes);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return bytes;
}

int64_t HAL_GetStorageAvailable(int32_t* status) {
  wpi::hal::init::CheckInit();
  int64_t bytes = 0;
  MRC_Status mrcStatus = MRC_Systemcore_GetStorageAvailable(&bytes);
  // Return without an error while waiting for the first reading.
  if (mrcStatus != MRC_STATUS_SUCCESS && mrcStatus != MRC_STATUS_NO_VALUE) {
    *status = HAL_INCOMPATIBLE_STATE;
    return 0;
  }
  *status = HAL_SUCCESS;
  return bytes;
}

HAL_Bool HAL_Initialize(void) {
  static std::atomic_bool initialized{false};
  static wpi::util::mutex initializeMutex;
  // Initial check, as if it's true initialization has finished
  if (initialized) {
    return true;
  }

  std::scoped_lock lock(initializeMutex);
  // Second check in case another thread was waiting
  if (initialized) {
    return true;
  }

  // Initialize system server first, other things might use it
  wpi::hal::InitializeSystemServer();

  wpi::hal::init::InitializeHAL();

  wpi::hal::init::HAL_IsInitialized.store(true);

  setlinebuf(stdin);
  setlinebuf(stdout);

  prctl(PR_SET_PDEATHSIG, SIGTERM);

  if (!wpi::hal::InitializeCanBuses()) {
    std::printf("Failed to initialize can buses\n");
    return false;
  }

  // // Return false if program failed to kill an existing program
  // if (!killExistingProgram(timeout, mode)) {
  //   return false;
  // }

  // WPILIB_NetworkCommunication_Reserve(nullptr);

  wpi::hal::InitializeDriverStation();

  dsStartTime = HAL_GetMonotonicTime();

  wpi::hal::WaitForInitialPacket();

  initialized = true;
  return true;
}

void HAL_Shutdown(void) {}

void HAL_SimPeriodicBefore(void) {}

void HAL_SimPeriodicAfter(void) {}

}  // extern "C"
