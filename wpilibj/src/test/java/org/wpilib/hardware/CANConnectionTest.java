// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware;

import static org.junit.jupiter.api.Assertions.assertFalse;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.pneumatic.PneumaticHub;
import org.wpilib.hardware.pneumatic.PneumaticsControlModule;
import org.wpilib.hardware.power.PowerDistribution;
import org.wpilib.hardware.power.PowerDistribution.ModuleType;

class CANConnectionTest {
  @Test
  void disconnectedBeforeFirstStatusFrame() {
    HAL.initialize();
    try (var pcm = new PneumaticsControlModule(CANPort.CAN_S0, 2);
        var ph = new PneumaticHub(CANPort.CAN_S0, 3);
        var pdp = new PowerDistribution(CANPort.CAN_S0, 4, ModuleType.CTRE);
        var pdh = new PowerDistribution(CANPort.CAN_S0, 5, ModuleType.REV)) {
      assertFalse(pcm.isConnected());
      assertFalse(ph.isConnected());
      assertFalse(pdp.isConnected());
      assertFalse(pdh.isConnected());
    }
  }
}
