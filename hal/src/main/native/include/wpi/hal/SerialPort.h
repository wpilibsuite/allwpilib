// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <stdint.h>

#include "wpi/hal/Types.h"

/**
 * @defgroup hal_serialport Serial Port Functions
 * @ingroup hal_capi
 * @{
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initializes a serial port.
 *
 * The port name is platform-specific. For example, it may be "COM3" on Windows
 * or "/dev/ttyUSB0" on Linux. On SystemCore, only one HAL handle can own a
 * device at a time, even if it has multiple names.
 *
 * @param[in] portName the operating system port name
 * @param[out] status the error code, or 0 for success
 * @return Serial Port Handle
 */
HAL_SerialPortHandle HAL_InitializeSerialPort(const char* portName,
                                              int32_t* status);

/**
 * Gets the raw serial port file descriptor from a handle.
 *
 * @param[in] handle the serial port handle
 * @param[out] status the error code, or 0 for success
 * @return the raw port descriptor
 */
int HAL_GetSerialFD(HAL_SerialPortHandle handle, int32_t* status);

/**
 * Sets the baud rate of a serial port.
 *
 * The default is 9600. Supported rates depend on the platform and device.
 *
 * @param[in] handle  the serial port handle
 * @param[in] baud    the baud rate to set
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialBaudRate(HAL_SerialPortHandle handle, int32_t baud,
                           int32_t* status);

/**
 * Sets the number of data bits on a serial port.
 *
 * Defaults to 8. Set one stop bit before switching between 5 data bits and
 * 6-8 data bits to avoid changing the stop bit count.
 *
 * @param[in] handle  the serial port handle
 * @param[in] bits    the number of data bits (5-8)
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialDataBits(HAL_SerialPortHandle handle, int32_t bits,
                           int32_t* status);

/**
 * Sets the number of parity bits on a serial port.
 *
 * Valid values are:
 *   0: None (default)
 *   1: Odd
 *   2: Even
 *   3: Mark - Means exists and always 1
 *   4: Space - Means exists and always 0
 *
 * @param[in] handle  the serial port handle
 * @param[in] parity  the parity bit mode (see remarks for valid values)
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialParity(HAL_SerialPortHandle handle, int32_t parity,
                         int32_t* status);

/**
 * Sets the number of stop bits on a serial port.
 *
 * Valid values are:
 *   10: One stop bit (default)
 *   15: One and a half stop bits (5 data bits only)
 *   20: Two stop bits (6-8 data bits only)
 *
 * @param[in] handle    the serial port handle
 * @param[in] stopBits  the stop bit value (see remarks for valid values)
 * @param[out] status   the error code, or 0 for success
 */
void HAL_SetSerialStopBits(HAL_SerialPortHandle handle, int32_t stopBits,
                           int32_t* status);

/**
 * Sets the write mode on a serial port.
 *
 * Valid values are:
 *   1: Flush on access (default)
 *   2: Flush when full
 *
 * @param[in] handle  the serial port handle
 * @param[in] mode    the mode to set (see remarks for valid values)
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialWriteMode(HAL_SerialPortHandle handle, int32_t mode,
                            int32_t* status);

/**
 * Sets the flow control mode of a serial port.
 *
 * Valid values are:
 *   0: None (default)
 *   1: XON-XOFF
 *   2: RTS-CTS
 *
 * @param[in] handle  the serial port handle
 * @param[in] flow    the mode to set (see remarks for valid values)
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialFlowControl(HAL_SerialPortHandle handle, int32_t flow,
                              int32_t* status);

/**
 * Sets the timeout for serial I/O transactions.
 *
 * @param[in] handle   the serial port handle
 * @param[in] timeout  the timeout in seconds
 * @param[out] status  the error code, or 0 for success
 */
void HAL_SetSerialTimeout(HAL_SerialPortHandle handle, double timeout,
                          int32_t* status);

/**
 * Sets the termination character that terminates a read.
 *
 * By default this is disabled.
 *
 * @param[in] handle      the serial port handle
 * @param[in] terminator  the termination character to set
 * @param[out] status     the error code, or 0 for success
 */
void HAL_EnableSerialTermination(HAL_SerialPortHandle handle, char terminator,
                                 int32_t* status);

/**
 * Disables a termination character for reads.
 *
 * @param[in] handle  the serial port handle
 * @param[out] status the error code, or 0 for success
 */
void HAL_DisableSerialTermination(HAL_SerialPortHandle handle, int32_t* status);

/**
 * Sets the size of the read buffer.
 *
 * Without termination, reads return when this many bytes are available, the
 * requested count is reached, or the timeout expires.
 *
 * @param[in] handle  the serial port handle
 * @param[in] size    the read buffer size
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialReadBufferSize(HAL_SerialPortHandle handle, int32_t size,
                                 int32_t* status);

/**
 * Sets the size of the write buffer.
 *
 * @param[in] handle  the serial port handle
 * @param[in] size    the write buffer size
 * @param[out] status the error code, or 0 for success
 */
void HAL_SetSerialWriteBufferSize(HAL_SerialPortHandle handle, int32_t size,
                                  int32_t* status);

/**
 * Gets the number of bytes currently in the read buffer.
 *
 * @param[in] handle  the serial port handle
 * @param[out] status the error code, or 0 for success
 * @return the number of bytes in the read buffer
 */
int32_t HAL_GetSerialBytesReceived(HAL_SerialPortHandle handle,
                                   int32_t* status);

/**
 * Reads data from the serial port.
 *
 * Returns when the timeout expires, the termination character is read, or the
 * requested count is reached. With termination disabled, the configured read
 * buffer size can cause the read to return sooner.
 *
 * @param[in] handle  the serial port handle
 * @param[out] buffer the buffer in which to store bytes read
 * @param[in] count   the number of bytes maximum to read
 * @param[out] status the error code, or 0 for success
 * @return the number of bytes actually read
 */
int32_t HAL_ReadSerial(HAL_SerialPortHandle handle, char* buffer, int32_t count,
                       int32_t* status);

/**
 * Writes data to the serial port.
 *
 * On SystemCore, a timeout before all bytes are accepted returns a short
 * count with status 0. Retry only the bytes after the accepted prefix.
 * If all bytes were accepted but sending the full buffer times out, status
 * is set to HAL_SERIAL_PORT_ERROR. Call HAL_FlushSerial() to retry sending
 * any buffered bytes.
 *
 * @param[in] handle  the serial port handle
 * @param[in] buffer  the buffer to write
 * @param[in] count   the number of bytes to write from the buffer
 * @param[out] status the error code, or 0 for success
 * @return the number of bytes accepted for transmission
 */
int32_t HAL_WriteSerial(HAL_SerialPortHandle handle, const char* buffer,
                        int32_t count, int32_t* status);

/**
 * Flushes the serial write buffer out to the port within the I/O timeout.
 *
 * @param[in] handle  the serial port handle
 * @param[out] status the error code, or 0 for success
 */
void HAL_FlushSerial(HAL_SerialPortHandle handle, int32_t* status);

/**
 * Clears the receive and transmit buffers of the serial port.
 *
 * @param[in] handle  the serial port handle
 * @param[out] status the error code, or 0 for success
 */
void HAL_ClearSerial(HAL_SerialPortHandle handle, int32_t* status);

/**
 * Closes a serial port.
 *
 * @param[in] handle  the serial port handle to close
 */
void HAL_CloseSerial(HAL_SerialPortHandle handle);
#ifdef __cplusplus
}  // extern "C"
#endif
/** @} */
