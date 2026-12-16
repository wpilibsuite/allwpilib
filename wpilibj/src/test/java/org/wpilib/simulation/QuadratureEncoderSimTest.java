// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.rotation.QuadratureEncoder;
import org.wpilib.simulation.testutils.DoubleCallback;
import org.wpilib.simulation.testutils.IntCallback;

class QuadratureEncoderSimTest {
  private static final double DEFAULT_DISTANCE_PER_PULSE = 0.0005;

  @Test
  void testRate() {
    HAL.initialize();

    try (QuadratureEncoder encoder = new QuadratureEncoder(0, 1)) {
      QuadratureEncoderSim sim = new QuadratureEncoderSim(encoder);
      sim.resetData();

      encoder.setDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

      DoubleCallback callback = new DoubleCallback();
      try (CallbackStore cb = sim.registerRateCallback(callback, false)) {
        sim.setRate(1.91);
        assertEquals(1.91, sim.getRate());
        assertTrue(callback.wasTriggered());
        assertEquals(1.91, callback.getSetValue());
      }
    }
  }

  @Test
  void testResetDataClearsRateCallbacks() {
    HAL.initialize();

    try (QuadratureEncoder encoder = new QuadratureEncoder(0, 1)) {
      QuadratureEncoderSim sim = new QuadratureEncoderSim(encoder);
      sim.resetData();

      DoubleCallback callback = new DoubleCallback();
      try (CallbackStore cb = sim.registerRateCallback(callback, false)) {
        sim.setRate(1.91);
        assertTrue(callback.wasTriggered());

        callback.reset();
        sim.resetData();
        sim.setRate(2.53);
        assertFalse(callback.wasTriggered());
      }
    }
  }

  @Test
  void testCount() {
    HAL.initialize();
    QuadratureEncoderSim.createForIndex(0).resetData();

    try (QuadratureEncoder encoder = new QuadratureEncoder(0, 1)) {
      QuadratureEncoderSim sim = new QuadratureEncoderSim(encoder);

      encoder.setDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

      IntCallback callback = new IntCallback();
      try (CallbackStore cb = sim.registerCountCallback(callback, false)) {
        sim.setCount(3504);
        assertEquals(3504, sim.getCount());

        assertTrue(callback.wasTriggered());
        assertEquals(3504, encoder.get());
        assertEquals(3504, QuadratureEncoderSim.createForChannel(0).getCount());
        assertEquals(3504, QuadratureEncoderSim.createForChannel(1).getCount());
        assertEquals("QuadratureEncoder", encoder.getTelemetryType());
        assertEquals(3504, callback.getSetValue());
      }
    }
  }

  @Test
  void testDistance() {
    HAL.initialize();

    try (QuadratureEncoder encoder = new QuadratureEncoder(0, 1)) {
      QuadratureEncoderSim sim = new QuadratureEncoderSim(encoder);
      sim.resetData();

      encoder.setDistancePerPulse(DEFAULT_DISTANCE_PER_PULSE);

      sim.setDistance(229.174);
      assertEquals(229.174, sim.getDistance());
      assertEquals(229.174, encoder.getDistance());
    }
  }

  @Test
  void testDistancePerPulse() {
    HAL.initialize();

    try (QuadratureEncoder encoder = new QuadratureEncoder(0, 1)) {
      QuadratureEncoderSim sim = new QuadratureEncoderSim(encoder);
      sim.resetData();

      DoubleCallback callback = new DoubleCallback();
      try (CallbackStore cb = sim.registerDistancePerPulseCallback(callback, false)) {
        sim.setDistancePerPulse(0.03405);
        assertEquals(0.03405, sim.getDistancePerPulse());
        assertEquals(0.03405, encoder.getDistancePerPulse());
        assertTrue(callback.wasTriggered());
        assertEquals(0.03405, callback.getSetValue());
      }
    }
  }
}
