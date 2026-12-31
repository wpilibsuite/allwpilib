// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.power;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.power.PowerDistribution.ModuleType;
import org.wpilib.simulation.PDPSim;

class PowerDistributionTest {
  @Test
  void sameIdOnDifferentBuses() {
    HAL.initialize();
    for (var type : ModuleType.values()) {
      try (var first = new PowerDistribution(CANPort.CAN_S0, 7, type)) {
        var secondSim = new PDPSim(CANPort.CAN_S1, 7);
        try (var second = new PowerDistribution(CANPort.CAN_S1, 7, type)) {
          assertEquals(7, second.getModule());
          assertEquals(type, second.getType());
          assertTrue(secondSim.getInitialized());
          new PDPSim(first).setVoltage(10.0);
          secondSim.setVoltage(12.0);
          assertEquals(10.0, first.getVoltage());
          assertEquals(12.0, second.getVoltage());
        }
        assertFalse(secondSim.getInitialized());
        try (var reopened = new PowerDistribution(CANPort.CAN_S1, 7, type)) {
          assertTrue(new PDPSim(reopened).getInitialized());
          assertEquals(10.0, first.getVoltage());
        }
      }
    }
  }

  @Test
  void testGetAllCurrents() {
    HAL.initialize();
    try (var pdp = new PowerDistribution(CANPort.CAN_S0, 1, ModuleType.REV)) {
      PDPSim sim = new PDPSim(pdp);

      for (int i = 0; i < pdp.getNumChannels(); i++) {
        sim.setCurrent(i, 24 - i);
      }
      double[] currents = pdp.getAllCurrents();
      for (int i = 0; i < pdp.getNumChannels(); i++) {
        assertEquals(24 - i, currents[i]);
      }
    }
  }
}
