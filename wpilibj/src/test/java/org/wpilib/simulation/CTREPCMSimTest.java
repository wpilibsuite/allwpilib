// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.pneumatic.CompressorConfigType;
import org.wpilib.hardware.pneumatic.DoubleSolenoid;
import org.wpilib.hardware.pneumatic.PneumaticsControlModule;
import org.wpilib.hardware.pneumatic.PneumaticsModuleType;
import org.wpilib.simulation.testutils.BooleanCallback;
import org.wpilib.simulation.testutils.DoubleCallback;

class CTREPCMSimTest {
  private static final CANPort BUS = CANPort.CAN_S0;

  @Test
  void sameIdOnDifferentBuses() {
    HAL.initialize();
    try (var first = new PneumaticsControlModule(CANPort.CAN_S0, 1);
        var second = new PneumaticsControlModule(CANPort.CAN_S1, 1)) {
      var firstSim = new CTREPCMSim(first);
      var secondSim = new CTREPCMSim(second);
      firstSim.setCompressorOn(false);
      secondSim.setCompressorOn(true);
      assertFalse(first.getCompressor());
      assertTrue(second.getCompressor());
    }
  }

  @Test
  void testInitialization() {
    HAL.initialize();

    CTREPCMSim sim = new CTREPCMSim(0);
    sim.resetData();
    assertFalse(sim.getInitialized());

    BooleanCallback callback = new BooleanCallback();

    try (CallbackStore cb = sim.registerInitializedCallback(callback, false);
        PneumaticsControlModule pcm = new PneumaticsControlModule(BUS)) {
      assertTrue(sim.getInitialized());
    }
    assertFalse(sim.getInitialized());
  }

  @Test
  void solenoidOutputTest() {
    HAL.initialize();

    try (PneumaticsControlModule pcm = new PneumaticsControlModule(BUS);
        DoubleSolenoid doubleSolenoid =
            new DoubleSolenoid(BUS, PneumaticsModuleType.CTRE_PCM, 3, 4)) {
      CTREPCMSim sim = new CTREPCMSim(0);
      sim.resetData();

      BooleanCallback callback3 = new BooleanCallback();
      BooleanCallback callback4 = new BooleanCallback();

      try (CallbackStore cb3 = sim.registerSolenoidOutputCallback(3, callback3, false);
          CallbackStore cb4 = sim.registerSolenoidOutputCallback(4, callback4, false)) {
        // Reverse
        callback3.reset();
        callback4.reset();
        doubleSolenoid.set(DoubleSolenoid.Value.REVERSE);
        assertFalse(callback3.wasTriggered());
        assertNull(callback3.getSetValue());
        assertTrue(callback4.wasTriggered());
        assertTrue(callback4.getSetValue());
        assertFalse(sim.getSolenoidOutput(3));
        assertTrue(sim.getSolenoidOutput(4));
        assertEquals(0x10, pcm.getSolenoids());

        // Forward
        callback3.reset();
        callback4.reset();
        doubleSolenoid.set(DoubleSolenoid.Value.FORWARD);
        assertTrue(callback3.wasTriggered());
        assertTrue(callback3.getSetValue());
        assertTrue(callback4.wasTriggered());
        assertFalse(callback4.getSetValue());
        assertTrue(sim.getSolenoidOutput(3));
        assertFalse(sim.getSolenoidOutput(4));
        assertEquals(0x8, pcm.getSolenoids());

        // Off
        callback3.reset();
        callback4.reset();
        doubleSolenoid.set(DoubleSolenoid.Value.OFF);
        assertTrue(callback3.wasTriggered());
        assertFalse(callback3.getSetValue());
        assertFalse(callback4.wasTriggered());
        assertNull(callback4.getSetValue());
        assertFalse(sim.getSolenoidOutput(3));
        assertFalse(sim.getSolenoidOutput(4));
        assertEquals(0x0, pcm.getSolenoids());
      }
    }
  }

  @Test
  void setCompressorOnTest() {
    HAL.initialize();

    CTREPCMSim sim = new CTREPCMSim(0);
    sim.resetData();
    BooleanCallback callback = new BooleanCallback();

    try (PneumaticsControlModule pcm = new PneumaticsControlModule(BUS);
        CallbackStore cb = sim.registerCompressorOnCallback(callback, false)) {
      assertFalse(pcm.getCompressor());
      assertFalse(sim.getCompressorOn());
      sim.setCompressorOn(true);
      assertTrue(pcm.getCompressor());
      assertTrue(sim.getCompressorOn());
      assertTrue(callback.wasTriggered());
      assertTrue(callback.getSetValue());
    }
  }

  @Test
  void setEnableDigital() {
    HAL.initialize();

    CTREPCMSim sim = new CTREPCMSim(0);
    sim.resetData();
    BooleanCallback callback = new BooleanCallback();

    try (PneumaticsControlModule pcm = new PneumaticsControlModule(BUS);
        CallbackStore cb = sim.registerClosedLoopEnabledCallback(callback, false)) {
      pcm.disableCompressor();
      assertEquals(pcm.getCompressorConfigType(), CompressorConfigType.DISABLED);

      pcm.enableCompressorDigital();
      assertTrue(sim.getClosedLoopEnabled());
      assertEquals(pcm.getCompressorConfigType(), CompressorConfigType.DIGITAL);
      assertTrue(callback.wasTriggered());
      assertTrue(callback.getSetValue());
    }
  }

  @Test
  void setPressureSwitchEnabledTest() {
    HAL.initialize();

    CTREPCMSim sim = new CTREPCMSim(0);
    sim.resetData();
    BooleanCallback callback = new BooleanCallback();

    try (PneumaticsControlModule pcm = new PneumaticsControlModule(BUS);
        CallbackStore cb = sim.registerPressureSwitchCallback(callback, false)) {
      assertFalse(pcm.getPressureSwitch());

      sim.setPressureSwitch(true);
      assertTrue(sim.getPressureSwitch());
      assertTrue(pcm.getPressureSwitch());
      assertTrue(callback.wasTriggered());
      assertTrue(callback.getSetValue());
    }
  }

  @Test
  void setCompressorCurrentTest() {
    HAL.initialize();

    CTREPCMSim sim = new CTREPCMSim(0);
    sim.resetData();
    DoubleCallback callback = new DoubleCallback();

    try (PneumaticsControlModule pcm = new PneumaticsControlModule(BUS);
        CallbackStore cb = sim.registerCompressorCurrentCallback(callback, false)) {
      assertFalse(pcm.getPressureSwitch());

      sim.setCompressorCurrent(35.04);
      assertEquals(35.04, sim.getCompressorCurrent());
      assertEquals(35.04, pcm.getCompressorCurrent());
      assertTrue(callback.wasTriggered());
      assertEquals(35.04, callback.getSetValue());
    }
  }
}
