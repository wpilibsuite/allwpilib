// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/hal/SerialPort.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

#include <asm/termbits.h>

#include "HALInitializer.hpp"
#include "wpi/hal/Errors.h"
#include "wpi/hal/handles/UnlimitedHandleResource.hpp"

#if __has_include("../SerialPortInternal.hpp")
#include "../SerialPortInternal.hpp"
#else
#include "../cpp/SerialPortInternal.hpp"
#endif

using namespace wpi::hal;

namespace {

using Clock = std::chrono::steady_clock;

struct SerialPortStorage;

struct SerialPorts {
  // Device reservations must outlive the handles that release them.
  std::mutex mutex;
  std::unordered_set<unsigned int> devices;
  UnlimitedHandleResource<HAL_SerialPortHandle, SerialPortStorage,
                          HAL_HandleEnum::SERIAL_PORT>
      handles;
};

SerialPorts* serialPorts;

struct SerialPortStorage {
  explicit SerialPortStorage(int fd) : fd{fd} {}

  ~SerialPortStorage() {
    close(fd);
    if (device) {
      std::scoped_lock lock{serialPorts->mutex};
      serialPorts->devices.erase(*device);
    }
  }

  int fd;
  std::optional<unsigned int> device;
  // Either lock protects reads of the timeout. Changing it requires both.
  double timeout = 5.0;
  std::mutex readMutex;
  bool terminationEnabled = false;
  char terminator = '\n';
  // Without a configured threshold, reads wait for the requested count.
  int32_t readBufferSize = std::numeric_limits<int32_t>::max();
  std::mutex writeMutex;
  bool flushOnAccess = true;
  size_t writeBufferSize = 1024;
  std::vector<char> writeBuffer;
  SerialPortTestHooks hooks;

  Clock::time_point Now() const {
    return hooks.now ? hooks.now() : Clock::now();
  }
};

std::shared_ptr<SerialPortStorage> GetSerialPort(HAL_SerialPortHandle handle,
                                                 int32_t* status) {
  auto port = serialPorts->handles.Get(handle);
  if (!port) {
    *status = HAL_HANDLE_ERROR;
  }
  return port;
}

bool GetTermios(SerialPortStorage& port, termios2* settings, int32_t* status) {
  if (ioctl(port.fd, TCGETS2, settings) != 0) {
    *status = HAL_SERIAL_PORT_ERROR;
    return false;
  }
  return true;
}

// Use termios2 for every settings change so custom speeds are preserved.
bool ApplyTermios(SerialPortStorage& port, const termios2& settings,
                  int32_t* status) {
  if (ioctl(port.fd, TCSETS2, &settings) != 0) {
    *status = HAL_SERIAL_PORT_ERROR;
    return false;
  }

  // Drivers can silently substitute supported framing even when TCSETS2
  // succeeds. Parity mode bits only matter when parity is enabled.
  termios2 actual;
  if (!GetTermios(port, &actual, status)) {
    return false;
  }
  tcflag_t framing = CSIZE | CSTOPB | PARENB;
  if (settings.c_cflag & PARENB) {
    framing |= PARODD;
#ifdef CMSPAR
    framing |= CMSPAR;
#endif
  }
  if ((actual.c_cflag & framing) != (settings.c_cflag & framing)) {
    *status = HAL_SERIAL_PORT_ERROR;
    return false;
  }
  return true;
}

// The HAL expresses stop bits in tenths. With five data bits, CSTOPB
// selects one and a half stop bits instead of two.
constexpr int32_t GetStopBits(tcflag_t flags) {
  if ((flags & CSTOPB) == 0) {
    return 10;
  }
  return (flags & CSIZE) == CS5 ? 15 : 20;
}

Clock::time_point GetDeadline(const SerialPortStorage& port) {
  auto now = port.Now();
  auto timeout = std::chrono::duration<double>{port.timeout};
  if (timeout >= Clock::time_point::max() - now) {
    return Clock::time_point::max();
  }
  return now + std::chrono::duration_cast<Clock::duration>(timeout);
}

bool DeadlineExpired(const SerialPortStorage& port,
                     Clock::time_point deadline) {
  // A zero timeout allows immediate I/O without waiting for readiness.
  return port.timeout > 0.0 && port.Now() >= deadline;
}

int GetPollTimeout(Clock::duration remaining) {
  if (remaining <= Clock::duration::zero()) {
    return 0;
  }

  auto milliseconds = std::chrono::ceil<std::chrono::milliseconds>(remaining);
  return static_cast<int>(
      std::min<int64_t>(milliseconds.count(), std::numeric_limits<int>::max()));
}

int Poll(const SerialPortStorage& port, int16_t events,
         Clock::time_point deadline) {
  pollfd descriptor{port.fd, events, 0};
  int result;
  do {
    int timeout = GetPollTimeout(deadline - port.Now());
    result = port.hooks.poll ? port.hooks.poll(&descriptor, timeout)
                             : poll(&descriptor, 1, timeout);
    if (result < 0 && errno != EINTR) {
      return result;
    }
    if (result > 0) {
      break;
    }
  } while (port.Now() < deadline);

  if (result > 0 && (descriptor.revents & (POLLERR | POLLHUP | POLLNVAL))) {
    errno = EIO;
    return -1;
  }
  // An interrupt at or beyond the deadline is a timeout, not an I/O error.
  return std::max(0, result);
}

size_t WriteBytes(SerialPortStorage& port, std::span<const char> data,
                  Clock::time_point deadline, int32_t* status) {
  size_t total = 0;
  while (total < data.size() && !DeadlineExpired(port, deadline)) {
    int pollResult = Poll(port, POLLOUT, deadline);
    if (pollResult == 0) {
      break;
    }
    if (pollResult < 0) {
      *status = HAL_SERIAL_PORT_ERROR;
      break;
    }

    ssize_t written = write(port.fd, data.data() + total, data.size() - total);
    if (written < 0 &&
        (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
      if (port.Now() >= deadline) {
        break;
      }
      continue;
    }
    if (written <= 0) {
      *status = HAL_SERIAL_PORT_ERROR;
      break;
    }
    total += static_cast<size_t>(written);
  }
  return total;
}

bool WritePending(SerialPortStorage& port, Clock::time_point deadline,
                  int32_t* status) {
  auto& buffer = port.writeBuffer;
  size_t written = WriteBytes(port, buffer, deadline, status);
  buffer.erase(buffer.begin(), buffer.begin() + written);
  // Leave timeouts to the caller so a write can return a short count.
  return buffer.empty();
}

bool DrainOutput(int fd, Clock::time_point deadline, int32_t* status) {
  // tcdrain() can wait indefinitely on a flow-controlled tty. Poll the driver
  // queue instead. This does not wait for bytes already in the hardware FIFO.
  while (true) {
    int pending;
    if (ioctl(fd, TIOCOUTQ, &pending) == 0) {
      if (pending == 0) {
        return true;
      }
    } else if (errno != EINTR) {
      break;
    }

    auto now = Clock::now();
    if (now >= deadline) {
      break;
    }
    std::this_thread::sleep_until(
        std::min(deadline, now + std::chrono::milliseconds{1}));
  }
  *status = HAL_SERIAL_PORT_ERROR;
  return false;
}

bool FlushOutput(SerialPortStorage& port, int32_t* status) {
  auto deadline = GetDeadline(port);
  if (!WritePending(port, deadline, status)) {
    *status = HAL_SERIAL_PORT_ERROR;
    return false;
  }
  return DrainOutput(port.fd, deadline, status);
}

}  // namespace

void wpi::hal::SetSerialPortTestHooks(HAL_SerialPortHandle handle,
                                      SerialPortTestHooks hooks) {
  if (auto port = serialPorts->handles.Get(handle)) {
    std::scoped_lock lock{port->readMutex, port->writeMutex};
    port->hooks = std::move(hooks);
  }
}

namespace wpi::hal::init {
void InitializeSerialPort() {
  static SerialPorts ports;
  serialPorts = &ports;
}
}  // namespace wpi::hal::init

extern "C" {
HAL_SerialPortHandle HAL_InitializeSerialPort(const char* portName,
                                              int32_t* status) {
  wpi::hal::init::CheckInit();

  if (!portName) {
    *status = HAL_NULL_PARAMETER;
    return HAL_INVALID_HANDLE;
  }

  int fd = open(portName, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) {
    *status = errno == ENOENT || errno == ENODEV ? HAL_SERIAL_PORT_NOT_FOUND
                                                 : HAL_SERIAL_PORT_OPEN_ERROR;
    return HAL_INVALID_HANDLE;
  }

  auto port = std::make_shared<SerialPortStorage>(fd);
  // Reserve the underlying tty before changing settings shared by all aliases.
  // Keep it reserved until the last in-flight operation releases the port.
  unsigned int device;
  if (ioctl(fd, TIOCGDEV, &device) != 0) {
    *status = HAL_SERIAL_PORT_ERROR;
    return HAL_INVALID_HANDLE;
  }
  {
    std::scoped_lock lock{serialPorts->mutex};
    if (!serialPorts->devices.insert(device).second) {
      *status = HAL_RESOURCE_IS_ALLOCATED;
      return HAL_INVALID_HANDLE;
    }
    port->device = device;
  }

  termios2 settings;
  if (!GetTermios(*port, &settings, status)) {
    return HAL_INVALID_HANDLE;
  }

  // Start in 8N1 raw mode without flow control, even on a reused tty.
  settings.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR |
                        ICRNL | IXON | IXOFF | IXANY);
  settings.c_oflag &= ~OPOST;
  settings.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
  settings.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS | CBAUD | CIBAUD);
  settings.c_cflag |= CLOCAL | CREAD | CS8 | B9600;
  settings.c_ispeed = 9600;
  settings.c_ospeed = 9600;
  settings.c_cc[VMIN] = 1;
  settings.c_cc[VTIME] = 0;
  settings.c_cc[VSTART] = 0x11;  // XON
  settings.c_cc[VSTOP] = 0x13;   // XOFF
  if (!ApplyTermios(*port, settings, status)) {
    return HAL_INVALID_HANDLE;
  }

  auto handle = serialPorts->handles.Allocate(port);
  if (handle == HAL_INVALID_HANDLE) {
    *status = HAL_NO_AVAILABLE_RESOURCES;
  }
  return handle;
}

void HAL_CloseSerial(HAL_SerialPortHandle handle) {
  serialPorts->handles.Free(handle);
}

int HAL_GetSerialFD(HAL_SerialPortHandle handle, int32_t* status) {
  auto port = GetSerialPort(handle, status);
  return port ? port->fd : -1;
}

void HAL_SetSerialBaudRate(HAL_SerialPortHandle handle, int32_t baud,
                           int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  if (baud < 0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  std::scoped_lock lock{port->readMutex, port->writeMutex};
  termios2 settings;
  if (!GetTermios(*port, &settings, status)) {
    return;
  }
  // Clear the input selector so the input rate follows the output rate.
  settings.c_cflag &= ~(CBAUD | CIBAUD);
  settings.c_cflag |= baud == 0 ? B0 : BOTHER;
  settings.c_ispeed = baud;
  settings.c_ospeed = baud;
  ApplyTermios(*port, settings, status);
}

void HAL_SetSerialDataBits(HAL_SerialPortHandle handle, int32_t bits,
                           int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  tcflag_t dataBits;
  switch (bits) {
    case 5:
      dataBits = CS5;
      break;
    case 6:
      dataBits = CS6;
      break;
    case 7:
      dataBits = CS7;
      break;
    case 8:
      dataBits = CS8;
      break;
    default:
      *status = HAL_PARAMETER_OUT_OF_RANGE;
      return;
  }

  std::scoped_lock lock{port->readMutex, port->writeMutex};
  termios2 settings;
  if (!GetTermios(*port, &settings, status)) {
    return;
  }
  auto flags = (settings.c_cflag & ~CSIZE) | dataBits;
  if (GetStopBits(flags) != GetStopBits(settings.c_cflag)) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  settings.c_cflag = flags;
  ApplyTermios(*port, settings, status);
}

void HAL_SetSerialParity(HAL_SerialPortHandle handle, int32_t parity,
                         int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  if (parity < 0 || parity > 4) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

#ifndef CMSPAR
  if (parity == 3 || parity == 4) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
#endif

  std::scoped_lock lock{port->readMutex, port->writeMutex};
  termios2 settings;
  if (!GetTermios(*port, &settings, status)) {
    return;
  }

  settings.c_cflag &= ~(PARENB | PARODD);
  settings.c_iflag &= ~INPCK;
#ifdef CMSPAR
  settings.c_cflag &= ~CMSPAR;
#endif
  if (parity != 0) {
    settings.c_cflag |= PARENB;
    settings.c_iflag |= INPCK;
  }
  if (parity == 1) {
    settings.c_cflag |= PARODD;
  }
#ifdef CMSPAR
  if (parity == 3 || parity == 4) {
    settings.c_cflag |= CMSPAR;
    if (parity == 3) {
      settings.c_cflag |= PARODD;
    }
  }
#endif
  ApplyTermios(*port, settings, status);
}

void HAL_SetSerialStopBits(HAL_SerialPortHandle handle, int32_t stopBits,
                           int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }
  std::scoped_lock lock{port->readMutex, port->writeMutex};
  termios2 settings;
  if (!GetTermios(*port, &settings, status)) {
    return;
  }
  if (stopBits == 10) {
    settings.c_cflag &= ~CSTOPB;
  } else {
    settings.c_cflag |= CSTOPB;
  }
  if (GetStopBits(settings.c_cflag) != stopBits) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }
  ApplyTermios(*port, settings, status);
}

void HAL_SetSerialWriteMode(HAL_SerialPortHandle handle, int32_t mode,
                            int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }
  if (mode != 1 && mode != 2) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  std::scoped_lock lock{port->writeMutex};
  bool flushOnAccess = mode == 1;
  if (flushOnAccess && !port->flushOnAccess && !FlushOutput(*port, status)) {
    return;
  }
  port->flushOnAccess = flushOnAccess;
}

void HAL_SetSerialFlowControl(HAL_SerialPortHandle handle, int32_t flow,
                              int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }
  if (flow < 0 || flow > 2) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  std::scoped_lock lock{port->readMutex, port->writeMutex};
  termios2 settings;
  if (!GetTermios(*port, &settings, status)) {
    return;
  }
  settings.c_iflag &= ~(IXON | IXOFF | IXANY);
  settings.c_cflag &= ~CRTSCTS;
  if (flow == 1) {
    settings.c_iflag |= IXON | IXOFF;
  } else if (flow == 2) {
    settings.c_cflag |= CRTSCTS;
  }
  ApplyTermios(*port, settings, status);
}

void HAL_SetSerialTimeout(HAL_SerialPortHandle handle, double timeout,
                          int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }
  if (!std::isfinite(timeout) || timeout < 0.0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  std::scoped_lock lock{port->readMutex, port->writeMutex};
  port->timeout = timeout;
}

void HAL_EnableSerialTermination(HAL_SerialPortHandle handle, char terminator,
                                 int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  std::scoped_lock lock{port->readMutex};
  port->terminator = terminator;
  port->terminationEnabled = true;
}

void HAL_DisableSerialTermination(HAL_SerialPortHandle handle,
                                  int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  std::scoped_lock lock{port->readMutex};
  port->terminationEnabled = false;
}

void HAL_SetSerialReadBufferSize(HAL_SerialPortHandle handle, int32_t size,
                                 int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }
  if (size < 1) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  std::scoped_lock lock{port->readMutex};
  port->readBufferSize = size;
}

void HAL_SetSerialWriteBufferSize(HAL_SerialPortHandle handle, int32_t size,
                                  int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }
  if (size < 1) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return;
  }

  std::scoped_lock lock{port->writeMutex};
  auto newSize = static_cast<size_t>(size);
  if (port->writeBuffer.size() >= newSize && !FlushOutput(*port, status)) {
    return;
  }
  port->writeBufferSize = newSize;
}

int32_t HAL_GetSerialBytesReceived(HAL_SerialPortHandle handle,
                                   int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return -1;
  }

  std::scoped_lock lock{port->readMutex};
  int count;
  if (ioctl(port->fd, FIONREAD, &count) != 0) {
    *status = HAL_SERIAL_PORT_ERROR;
    return -1;
  }
  return count;
}

int32_t HAL_ReadSerial(HAL_SerialPortHandle handle, char* buffer, int32_t count,
                       int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return -1;
  }
  if (!buffer && count != 0) {
    *status = HAL_NULL_PARAMETER;
    return -1;
  }
  if (count < 0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return -1;
  }

  std::scoped_lock lock{port->readMutex};
  auto deadline = GetDeadline(*port);
  // Terminated reads still wait for a delimiter, the count, or the timeout.
  int32_t minCount =
      port->terminationEnabled ? count : std::min(count, port->readBufferSize);
  int32_t total = 0;
  while (total < minCount && !DeadlineExpired(*port, deadline)) {
    int pollResult = Poll(*port, POLLIN, deadline);
    if (pollResult == 0) {
      break;
    }
    if (pollResult < 0) {
      *status = HAL_SERIAL_PORT_ERROR;
      return total == 0 ? -1 : total;
    }

    auto bytesToRead = port->terminationEnabled ? 1 : count - total;
    ssize_t bytesRead = read(port->fd, buffer + total, bytesToRead);
    if (bytesRead < 0) {
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) {
        if (port->Now() >= deadline) {
          break;
        }
        continue;
      }
      *status = HAL_SERIAL_PORT_ERROR;
      return total == 0 ? -1 : total;
    }
    if (bytesRead == 0) {
      break;
    }

    total += static_cast<int32_t>(bytesRead);
    if (port->terminationEnabled && buffer[total - 1] == port->terminator) {
      break;
    }
  }
  return total;
}

int32_t HAL_WriteSerial(HAL_SerialPortHandle handle, const char* buffer,
                        int32_t count, int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return -1;
  }
  if (!buffer && count != 0) {
    *status = HAL_NULL_PARAMETER;
    return -1;
  }
  if (count < 0) {
    *status = HAL_PARAMETER_OUT_OF_RANGE;
    return -1;
  }

  if (count == 0) {
    return 0;
  }

  std::scoped_lock lock{port->writeMutex};
  auto deadline = GetDeadline(*port);
  auto data = std::span{buffer, static_cast<size_t>(count)};
  size_t accepted = 0;
  int32_t writeStatus = 0;
  if (port->flushOnAccess) {
    accepted = WriteBytes(*port, data, deadline, &writeStatus);
    if (accepted == data.size()) {
      DrainOutput(port->fd, deadline, &writeStatus);
    }
  } else {
    auto& pending = port->writeBuffer;
    while (true) {
      if (pending.size() == port->writeBufferSize &&
          !WritePending(*port, deadline, &writeStatus)) {
        // A short count signals a timeout without hiding the retry offset
        // from callers. A full count alone would incorrectly signal success.
        if (accepted == data.size()) {
          writeStatus = HAL_SERIAL_PORT_ERROR;
        }
        break;
      }
      if (accepted == data.size() || DeadlineExpired(*port, deadline)) {
        break;
      }
      size_t chunk = std::min(data.size() - accepted,
                              port->writeBufferSize - pending.size());
      auto next = data.subspan(accepted, chunk);
      pending.insert(pending.end(), next.begin(), next.end());
      accepted += chunk;
    }
  }
  if (writeStatus != 0) {
    *status = writeStatus;
    if (accepted == 0) {
      return -1;
    }
  }
  return static_cast<int32_t>(accepted);
}

void HAL_FlushSerial(HAL_SerialPortHandle handle, int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  std::scoped_lock lock{port->writeMutex};
  FlushOutput(*port, status);
}

void HAL_ClearSerial(HAL_SerialPortHandle handle, int32_t* status) {
  auto port = GetSerialPort(handle, status);
  if (!port) {
    return;
  }

  std::scoped_lock lock{port->readMutex, port->writeMutex};
  port->writeBuffer.clear();
  if (ioctl(port->fd, TCFLSH, TCIOFLUSH) != 0) {
    *status = HAL_SERIAL_PORT_ERROR;
  }
}
}  // extern "C"
