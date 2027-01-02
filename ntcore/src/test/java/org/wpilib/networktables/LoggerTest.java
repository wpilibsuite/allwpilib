// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicBoolean;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.wpilib.util.WPIUtilJNI;

class LoggerTest {
  private NetworkTableInstance m_clientInst;

  @BeforeEach
  protected void setUp() {
    m_clientInst = NetworkTableInstance.create();
  }

  @AfterEach
  protected void tearDown() {
    m_clientInst.close();
  }

  @Test
  void addMessageTest() throws InterruptedException {
    var logged = new AtomicBoolean();
    final int handle = m_clientInst.addLogger(LogMessage.INFO, 100, event -> logged.set(true));

    m_clientInst.startClient("client");
    assertTrue(m_clientInst.getNetworkMode().contains(NetworkTableInstance.NetworkMode.CLIENT));
    m_clientInst.setServer("127.0.0.1", 10000);
    assertFalse(WPIUtilJNI.waitForObjectTimeout(handle, 30.0));
    assertTrue(m_clientInst.waitForListenerQueue(30.0));
    assertTrue(logged.get(), "No client log message received");
  }
}
