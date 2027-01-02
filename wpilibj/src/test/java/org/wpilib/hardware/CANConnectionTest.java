// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.EnumSource;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.pneumatic.PneumaticHub;
import org.wpilib.hardware.pneumatic.PneumaticsControlModule;
import org.wpilib.hardware.power.PowerDistribution;
import org.wpilib.hardware.power.PowerDistribution.ModuleType;
import org.wpilib.simulation.PDPSim;

class CANConnectionTest {
  @Test
  void pneumaticsDisconnectedBeforeFirstStatusFrame() {
    HAL.initialize();
    try (var pcm = new PneumaticsControlModule(CANPort.CAN_S0, 2);
        var ph = new PneumaticHub(CANPort.CAN_S0, 3)) {
      assertFalse(pcm.isConnected());
      assertFalse(ph.isConnected());
    }
  }

  @ParameterizedTest
  @EnumSource(ModuleType.class)
  void powerDistributionDisconnectedBeforeFirstStatusFrame(ModuleType type) {
    HAL.initialize();
    var sim = new PDPSim(0);
    try (var device = new PowerDistribution(CANPort.CAN_S0, 0, type)) {
      assertTrue(sim.getInitialized());
      assertFalse(device.isConnected());
    }
    assertFalse(sim.getInitialized());
  }
}
