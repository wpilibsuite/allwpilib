// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.bus;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;

import org.junit.jupiter.api.Test;

class SerialPortTest {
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
