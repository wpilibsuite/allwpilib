// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.bus;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;

import org.junit.jupiter.api.Test;

class SerialPortTest {
  @Test
  void invalidSettingsThrowEvenWithoutDevice() {
    String name = "/dev/wpilib-missing-serial-port";
    assertThrows(IllegalArgumentException.class, () -> new SerialPort(-1, name));
    assertThrows(IllegalArgumentException.class, () -> new SerialPort(115200, name, 9));
    // The data bit count must be checked before narrowing it to a byte for JNI.
    assertThrows(IllegalArgumentException.class, () -> new SerialPort(115200, name, 264));
    assertThrows(
        IllegalArgumentException.class,
        () ->
            new SerialPort(
                115200, name, 8, SerialPort.Parity.NONE, SerialPort.StopBits.ONE_POINT_FIVE));
    assertThrows(
        IllegalArgumentException.class,
        () -> new SerialPort(115200, name, 5, SerialPort.Parity.NONE, SerialPort.StopBits.TWO));
    assertThrows(NullPointerException.class, () -> new SerialPort(115200, null));
  }

  @Test
  void missingPortStaysClosed() {
    try (var port = new SerialPort(115200, "/dev/wpilib-missing-serial-port")) {
      assertFalse(port.isOpen());

      port.setReadBufferSize(1);
      port.enableTermination();
      assertEquals(0, port.getBytesReceived());
      assertEquals(0, port.read(1).length);
      assertEquals("", port.readString());
      assertEquals(0, port.writeString("test"));
      port.flush();
      port.reset();
    }
  }
}
