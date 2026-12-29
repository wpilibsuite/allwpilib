// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <string_view>

#include "wpi/hal/SerialPort.h"
#include "wpi/units/time.hpp"
#include "wpi/util/Handle.hpp"

namespace wpi {

/**
 * Driver for serial ports.
 *
 * Invalid settings and attempts to open a port already in use by another
 * SerialPort throw an exception. If the device is missing or the driver
 * fails during setup, the port stays closed. Use IsOpen() to check for
 * success. While closed, reads and writes transfer zero bytes and
 * configuration calls have no effect.
 */
class SerialPort {
 public:
  /**
   * Represents the parity to use for serial communications.
   */
  enum class Parity {
    /// No parity.
    NONE = 0,
    /// Odd parity.
    ODD = 1,
    /// Even parity.
    EVEN = 2,
    /// Parity bit always on.
    MARK = 3,
    /// Parity bit always off.
    SPACE = 4
  };

  /**
   * Represents the number of stop bits to use for Serial Communication.
   */
  enum class StopBits {
    /// One stop bit.
    ONE = 10,
    /// One and a half stop bits (5 data bits only).
    ONE_POINT_FIVE = 15,
    /// Two stop bits (6-8 data bits only).
    TWO = 20
  };

  /**
   * Represents what type of flow control to use for serial communication.
   */
  enum class FlowControl {
    /// No flow control.
    NONE = 0,
    /// XON/XOFF flow control.
    XON_XOFF = 1,
    /// RTS/CTS flow control.
    RTS_CTS = 2
  };

  /**
   * Represents which type of buffer mode to use when writing to a serial port.
   */
  enum class WriteBufferMode {
    /// Flush the buffer on each access.
    FLUSH_ON_ACCESS = 1,
    /// Flush the buffer when it is full.
    FLUSH_WHEN_FULL = 2
  };

  /**
   * Create an instance of a Serial Port class.
   *
   * @param baudRate The baud rate to configure the serial port.
   * @param portName The operating system port name (for example, "COM3" or
   *                 "/dev/ttyUSB0").
   * @param dataBits The number of data bits per transfer.  Valid values are
   *                 between 5 and 8 bits.
   * @param parity   Select the type of parity checking to use.
   * @param stopBits The number of stop bits to use as defined by the enum
   *                 StopBits.
   */
  SerialPort(int baudRate, std::string_view portName, int dataBits = 8,
             Parity parity = Parity::NONE, StopBits stopBits = StopBits::ONE);

  SerialPort(SerialPort&& rhs) = default;
  SerialPort& operator=(SerialPort&& rhs) = default;

  /**
   * Returns whether the port was opened and configured successfully.
   *
   * This does not check whether the device is still connected.
   *
   * @return True if this object owns an open port.
   */
  bool IsOpen() const { return m_portHandle != HAL_INVALID_HANDLE; }

  /**
   * Set the type of flow control to enable on this port.
   *
   * By default, flow control is disabled.
   */
  void SetFlowControl(FlowControl flowControl);

  /**
   * Enable termination and specify the termination character.
   *
   * Termination is currently only implemented for receive.
   * When the terminator is received, the Read() or Scanf() will return
   * fewer bytes than requested, stopping after the terminator.
   *
   * @param terminator The character to use for termination.
   */
  void EnableTermination(char terminator = '\n');

  /**
   * Disable termination behavior.
   */
  void DisableTermination();

  /**
   * Get the number of bytes currently available to read from the serial port.
   *
   * @return The number of bytes available to read
   */
  int GetBytesReceived();

  /**
   * Read raw bytes out of the buffer.
   *
   * @param buffer Pointer to the buffer to store the bytes in.
   * @param count  The maximum number of bytes to read.
   * @return The number of bytes actually read into the buffer.
   */
  int Read(char* buffer, int count);

  /**
   * Write raw bytes to the buffer.
   *
   * @param buffer Pointer to the buffer to read the bytes from.
   * @param count  The maximum number of bytes to write.
   * @return The number of bytes accepted for transmission. If a timeout
   *         causes a short write, retry only the remaining bytes.
   */
  int Write(const char* buffer, int count);

  /**
   * Write raw bytes to the buffer.
   *
   * Use Write({data, len}) to get a buffer that is shorter than the length of
   * the string.
   *
   * @param buffer the buffer to read the bytes from.
   * @return The number of bytes accepted for transmission. If a timeout
   *         causes a short write, retry only the remaining bytes.
   */
  int Write(std::string_view buffer);

  /**
   * Configure the timeout of the serial port.
   *
   * This defines the timeout for transactions with the hardware.
   * It will affect reads and very large writes.
   *
   * @param timeout The time to wait for I/O.
   */
  void SetTimeout(wpi::units::second_t timeout);

  /**
   * Specify the size of the input buffer.
   *
   * When termination is disabled, Read waits for this many bytes or the
   * requested count, whichever is smaller. Set this to 1 to return as soon
   * as data is available.
   *
   * If the buffer is not filled before the read timeout expires, all
   * data that has been received so far will be returned.
   *
   * @param size The read buffer size.
   */
  void SetReadBufferSize(int size);

  /**
   * Specify the size of the output buffer.
   *
   * Specify the amount of data that can be stored before being
   * transmitted to the device.
   *
   * @param size The write buffer size.
   */
  void SetWriteBufferSize(int size);

  /**
   * Specify the flushing behavior of the output buffer.
   *
   * When set to FLUSH_ON_ACCESS, data is synchronously written to the serial
   * port after each call to either Printf() or Write().
   *
   * When set to FLUSH_WHEN_FULL, data will only be written to the serial port
   * when the buffer is full or when Flush() is called.
   *
   * @param mode The write buffer mode.
   */
  void SetWriteBufferMode(WriteBufferMode mode);

  /**
   * Force the output buffer to be written to the port.
   *
   * This is used when SetWriteBufferMode() is set to FLUSH_WHEN_FULL to force a
   * flush before the buffer is full.
   */
  void Flush();

  /**
   * Reset the serial port driver to a known state.
   *
   * Empty the transmit and receive buffers in the device and formatted I/O.
   */
  void Reset();

 private:
  wpi::util::Handle<HAL_SerialPortHandle, HAL_CloseSerial> m_portHandle;
};

}  // namespace wpi
