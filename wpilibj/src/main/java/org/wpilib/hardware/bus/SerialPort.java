// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.bus;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.nio.charset.StandardCharsets;
import org.wpilib.driverstation.DriverStationErrors;
import org.wpilib.hardware.hal.HALUtil;
import org.wpilib.hardware.hal.SerialPortJNI;
import org.wpilib.hardware.hal.util.AllocationException;
import org.wpilib.hardware.hal.util.UncleanStatusException;
import org.wpilib.util.UsageReporting;

/**
 * Driver for serial ports.
 *
 * <p>Invalid settings and attempts to open a port already in use by another SerialPort throw an
 * exception. If the device is missing or the driver fails during setup, the port stays closed. Use
 * {@link #isOpen()} to check for success. While closed, reads and writes transfer zero bytes and
 * configuration calls have no effect.
 */
public class SerialPort implements AutoCloseable {
  // Read operations hold m_readLock. Writes and shared configuration hold this object's monitor.
  // Close takes both locks because the HAL can immediately reuse a freed handle.
  private final Object m_readLock = new Object();
  private volatile int m_portHandle;

  /** Represents the parity to use for serial communications. */
  public enum Parity {
    /** No parity. */
    NONE(0),
    /** Odd parity. */
    ODD(1),
    /** Even parity. */
    EVEN(2),
    /** Parity bit always on. */
    MARK(3),
    /** Parity bit always off. */
    SPACE(4);

    /** Parity value. */
    public final int value;

    Parity(int value) {
      this.value = value;
    }
  }

  /** Represents the number of stop bits to use for Serial Communication. */
  public enum StopBits {
    /** One stop bit. */
    ONE(10),
    /** One and a half stop bits (5 data bits only). */
    ONE_POINT_FIVE(15),
    /** Two stop bits (6-8 data bits only). */
    TWO(20);

    /** StopBits value. */
    public final int value;

    StopBits(int value) {
      this.value = value;
    }
  }

  /** Represents what type of flow control to use for serial communication. */
  public enum FlowControl {
    /** No flow control. */
    NONE(0),
    /** XON/XOFF flow control. */
    XON_XOFF(1),
    /** RTS/CTS flow control. */
    RTS_CTS(2);

    /** FlowControl value. */
    public final int value;

    FlowControl(int value) {
      this.value = value;
    }
  }

  /** Represents which type of buffer mode to use when writing to a serial port. */
  public enum WriteBufferMode {
    /** Flush the buffer on each access. */
    FLUSH_ON_ACCESS(1),
    /** Flush the buffer when it is full. */
    FLUSH_WHEN_FULL(2);

    /** WriteBufferMode value. */
    public final int value;

    WriteBufferMode(int value) {
      this.value = value;
    }
  }

  /**
   * Create an instance of a Serial Port class.
   *
   * @param baudRate The baud rate to configure the serial port.
   * @param portName The operating system port name (for example, "COM3" or "/dev/ttyUSB0").
   * @param dataBits The number of data bits per transfer. Valid values are between 5 and 8 bits.
   * @param parity Select the type of parity checking to use.
   * @param stopBits The number of stop bits to use as defined by the enum StopBits.
   * @throws AllocationException if another SerialPort already owns the port
   * @throws IllegalArgumentException if the serial settings are invalid
   */
  public SerialPort(
      final int baudRate, String portName, final int dataBits, Parity parity, StopBits stopBits) {
    // Check arguments even when the device is absent or running in simulation.
    requireNonNullParam(portName, "portName", "SerialPort");
    requireNonNullParam(parity, "parity", "SerialPort");
    requireNonNullParam(stopBits, "stopBits", "SerialPort");
    if (baudRate < 0) {
      throw new IllegalArgumentException("baudRate must be nonnegative, got " + baudRate);
    }
    if (dataBits < 5 || dataBits > 8) {
      throw new IllegalArgumentException("dataBits must be between 5 and 8, got " + dataBits);
    }
    if ((stopBits == StopBits.ONE_POINT_FIVE && dataBits != 5)
        || (stopBits == StopBits.TWO && dataBits == 5)) {
      throw new IllegalArgumentException("Invalid stop bits for " + dataBits + " data bits");
    }

    boolean initialized = false;
    try {
      m_portHandle = SerialPortJNI.serialInitializePort(portName);
      if (!isOpen()) {
        return;
      }

      SerialPortJNI.serialSetBaudRate(m_portHandle, baudRate);
      SerialPortJNI.serialSetDataBits(m_portHandle, (byte) dataBits);
      SerialPortJNI.serialSetParity(m_portHandle, (byte) parity.value);
      SerialPortJNI.serialSetStopBits(m_portHandle, (byte) stopBits.value);

      // Return as soon as data is available.
      setReadBufferSize(1);
      setTimeout(5.0);
      setWriteBufferMode(WriteBufferMode.FLUSH_ON_ACCESS);
      disableTermination();

      UsageReporting.reportUsage("SerialPort[" + portName + "]", "");
      initialized = true;
    } catch (UncleanStatusException e) {
      if (e.getStatus() == HALUtil.PARAMETER_OUT_OF_RANGE
          || e.getStatus() == HALUtil.NULL_PARAMETER) {
        throw e;
      }
      DriverStationErrors.reportError(
          "Failed to initialize serial port " + portName + ": " + e.getMessage(),
          e.getStackTrace());
    } finally {
      if (!initialized) {
        closePort();
      }
    }
  }

  /**
   * Create an instance of a Serial Port class. Defaults to one stop bit.
   *
   * @param baudRate The baud rate to configure the serial port.
   * @param portName The operating system port name (for example, "COM3" or "/dev/ttyUSB0").
   * @param dataBits The number of data bits per transfer. Valid values are between 5 and 8 bits.
   * @param parity Select the type of parity checking to use.
   */
  public SerialPort(final int baudRate, String portName, final int dataBits, Parity parity) {
    this(baudRate, portName, dataBits, parity, StopBits.ONE);
  }

  /**
   * Create an instance of a Serial Port class. Defaults to no parity and one stop bit.
   *
   * @param baudRate The baud rate to configure the serial port.
   * @param portName The operating system port name (for example, "COM3" or "/dev/ttyUSB0").
   * @param dataBits The number of data bits per transfer. Valid values are between 5 and 8 bits.
   */
  public SerialPort(final int baudRate, String portName, final int dataBits) {
    this(baudRate, portName, dataBits, Parity.NONE, StopBits.ONE);
  }

  /**
   * Create an instance of a Serial Port class. Defaults to 8 databits, no parity, and one stop bit.
   *
   * @param baudRate The baud rate to configure the serial port.
   * @param portName The operating system port name (for example, "COM3" or "/dev/ttyUSB0").
   */
  public SerialPort(final int baudRate, String portName) {
    this(baudRate, portName, 8, Parity.NONE, StopBits.ONE);
  }

  @Override
  public synchronized void close() {
    synchronized (m_readLock) {
      closePort();
    }
  }

  private void closePort() {
    if (isOpen()) {
      SerialPortJNI.serialClose(m_portHandle);
      m_portHandle = 0;
    }
  }

  /**
   * Returns whether the port was opened and configured successfully and has not been closed.
   *
   * <p>This does not check whether the device is still connected.
   *
   * @return True if this object owns an open port.
   */
  public final boolean isOpen() {
    return m_portHandle != 0;
  }

  /**
   * Set the type of flow control to enable on this port.
   *
   * <p>By default, flow control is disabled.
   *
   * @param flowControl the flow control mode to use
   */
  public synchronized void setFlowControl(FlowControl flowControl) {
    if (isOpen()) {
      SerialPortJNI.serialSetFlowControl(m_portHandle, (byte) flowControl.value);
    }
  }

  /**
   * Enable termination and specify the termination character.
   *
   * <p>Termination is currently only implemented for receive. When the terminator is received, the
   * read() or readString() will return fewer bytes than requested, stopping after the terminator.
   *
   * @param terminator The character to use for termination.
   */
  public void enableTermination(char terminator) {
    synchronized (m_readLock) {
      if (isOpen()) {
        SerialPortJNI.serialEnableTermination(m_portHandle, terminator);
      }
    }
  }

  /**
   * Enable termination with the default terminator '\n'.
   *
   * <p>Termination is currently only implemented for receive. When the terminator is received, the
   * read() or readString() will return fewer bytes than requested, stopping after the terminator.
   *
   * <p>The default terminator is '\n'
   */
  public void enableTermination() {
    enableTermination('\n');
  }

  /** Disable termination behavior. */
  public final void disableTermination() {
    synchronized (m_readLock) {
      if (isOpen()) {
        SerialPortJNI.serialDisableTermination(m_portHandle);
      }
    }
  }

  /**
   * Get the number of bytes currently available to read from the serial port.
   *
   * @return The number of bytes available to read.
   */
  public int getBytesReceived() {
    synchronized (m_readLock) {
      return isOpen() ? SerialPortJNI.serialGetBytesReceived(m_portHandle) : 0;
    }
  }

  /**
   * Read a string out of the buffer. Reads the entire contents of the buffer
   *
   * @return The read string
   */
  public String readString() {
    return readString(getBytesReceived());
  }

  /**
   * Read a string out of the buffer. Reads the entire contents of the buffer
   *
   * @param count the number of characters to read into the string
   * @return The read string
   */
  public String readString(int count) {
    byte[] out = read(count);
    return new String(out, StandardCharsets.US_ASCII);
  }

  /**
   * Read raw bytes out of the buffer.
   *
   * @param count The maximum number of bytes to read.
   * @return An array of the read bytes
   */
  public byte[] read(final int count) {
    byte[] dataReceivedBuffer;
    int gotten;
    synchronized (m_readLock) {
      if (!isOpen()) {
        return new byte[0];
      }
      dataReceivedBuffer = new byte[count];
      gotten = SerialPortJNI.serialRead(m_portHandle, dataReceivedBuffer, count);
    }
    if (gotten == count) {
      return dataReceivedBuffer;
    }
    byte[] retVal = new byte[gotten];
    System.arraycopy(dataReceivedBuffer, 0, retVal, 0, gotten);
    return retVal;
  }

  /**
   * Write raw bytes to the serial port.
   *
   * @param buffer The buffer of bytes to write.
   * @param count The maximum number of bytes to write.
   * @return The number of bytes accepted for transmission. If a timeout causes a short write, retry
   *     only the remaining bytes.
   */
  public synchronized int write(byte[] buffer, int count) {
    if (buffer.length < count) {
      throw new IllegalArgumentException("buffer is too small, must be at least " + count);
    }
    return isOpen() ? SerialPortJNI.serialWrite(m_portHandle, buffer, count) : 0;
  }

  /**
   * Write a string to the serial port.
   *
   * @param data The string to write to the serial port.
   * @return The number of bytes accepted for transmission. If a timeout causes a short write, retry
   *     only the remaining bytes.
   */
  public int writeString(String data) {
    return write(data.getBytes(StandardCharsets.UTF_8), data.length());
  }

  /**
   * Configure the timeout of the serial port.
   *
   * <p>This defines the timeout for transactions with the hardware. It will affect reads if less
   * bytes are available than the read buffer size (defaults to 1) and very large writes.
   *
   * @param timeout The number of seconds to wait for I/O.
   */
  public final synchronized void setTimeout(double timeout) {
    if (isOpen()) {
      SerialPortJNI.serialSetTimeout(m_portHandle, timeout);
    }
  }

  /**
   * Specify the size of the input buffer.
   *
   * <p>When termination is disabled, read waits for this many bytes or the requested count,
   * whichever is smaller. Set this to 1 to return as soon as data is available.
   *
   * <p>If the buffer is not filled before the read timeout expires, all data that has been received
   * so far will be returned.
   *
   * @param size The read buffer size.
   */
  public final void setReadBufferSize(int size) {
    synchronized (m_readLock) {
      if (isOpen()) {
        SerialPortJNI.serialSetReadBufferSize(m_portHandle, size);
      }
    }
  }

  /**
   * Specify the size of the output buffer.
   *
   * <p>Specify the amount of data that can be stored before being transmitted to the device.
   *
   * @param size The write buffer size.
   */
  public synchronized void setWriteBufferSize(int size) {
    if (isOpen()) {
      SerialPortJNI.serialSetWriteBufferSize(m_portHandle, size);
    }
  }

  /**
   * Specify the flushing behavior of the output buffer.
   *
   * <p>When set to FLUSH_ON_ACCESS, data is synchronously written to the serial port after each
   * call to either print() or write().
   *
   * <p>When set to FLUSH_WHEN_FULL, data will only be written to the serial port when the buffer is
   * full or when flush() is called.
   *
   * @param mode The write buffer mode.
   */
  public final synchronized void setWriteBufferMode(WriteBufferMode mode) {
    if (isOpen()) {
      SerialPortJNI.serialSetWriteMode(m_portHandle, (byte) mode.value);
    }
  }

  /**
   * Force the output buffer to be written to the port.
   *
   * <p>This is used when setWriteBufferMode() is set to FLUSH_WHEN_FULL to force a flush before the
   * buffer is full.
   */
  public synchronized void flush() {
    if (isOpen()) {
      SerialPortJNI.serialFlush(m_portHandle);
    }
  }

  /**
   * Reset the serial port driver to a known state.
   *
   * <p>Empty the transmit and receive buffers in the device and formatted I/O.
   */
  public synchronized void reset() {
    if (isOpen()) {
      SerialPortJNI.serialClear(m_portHandle);
    }
  }
}
