// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.imu;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.wpilib.units.Units.Degrees;

import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.util.UncleanStatusException;
import org.wpilib.math.geometry.Quaternion;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.simulation.CallbackStore;
import org.wpilib.simulation.OnboardIMUSim;
import org.wpilib.simulation.testutils.DoubleCallback;
import org.wpilib.telemetry.MockTelemetryBackend;
import org.wpilib.telemetry.MockTelemetryBackend.LogStringValue;
import org.wpilib.telemetry.MockTelemetryBackend.SetPropertyValue;
import org.wpilib.telemetry.Telemetry;
import org.wpilib.telemetry.TelemetryRegistry;

class OnboardIMUTest {
  @BeforeEach
  @AfterEach
  void resetData() {
    HAL.initialize();
    OnboardIMUSim.setAngleX(0);
    OnboardIMUSim.setAngleY(0);
    OnboardIMUSim.setAngleZ(0);
    OnboardIMUSim.setGyroRateX(0);
    OnboardIMUSim.setGyroRateY(0);
    OnboardIMUSim.setGyroRateZ(0);
    OnboardIMUSim.setAccelX(0);
    OnboardIMUSim.setAccelY(0);
    OnboardIMUSim.setAccelZ(0);
    OnboardIMUSim.setYaw(0);
  }

  @Test
  void testOnboardIMU() {
    OnboardIMU imu = new OnboardIMU(OnboardIMU.MountOrientation.FLAT);

    assertEquals(0.0, imu.getAngleX());
    assertEquals(0.0, imu.getAngleY());
    assertEquals(0.0, imu.getAngleZ());

    assertEquals(0.0, imu.getGyroRateX());
    assertEquals(0.0, imu.getGyroRateY());
    assertEquals(0.0, imu.getGyroRateZ());

    assertEquals(0.0, imu.getAccelX());
    assertEquals(0.0, imu.getAccelY());
    assertEquals(0.0, imu.getAccelZ());

    assertEquals(0.0, imu.getYawRadians());
    assertEquals(new Quaternion(), imu.getQuaternion());

    OnboardIMUSim.setAngleX(1);
    OnboardIMUSim.setAngleY(2);
    OnboardIMUSim.setAngleZ(3);

    OnboardIMUSim.setGyroRateX(3.504);
    OnboardIMUSim.setGyroRateY(1.91);
    OnboardIMUSim.setGyroRateZ(22.9);

    OnboardIMUSim.setAccelX(-1);
    OnboardIMUSim.setAccelY(-2);
    OnboardIMUSim.setAccelZ(-3);

    OnboardIMUSim.setYaw(1.234);

    assertEquals(1.0, imu.getAngleX());
    assertEquals(2.0, imu.getAngleY());
    assertEquals(3.0, imu.getAngleZ());

    assertEquals(3.504, imu.getGyroRateX());
    assertEquals(1.91, imu.getGyroRateY());
    assertEquals(22.9, imu.getGyroRateZ());

    assertEquals(-1.0, imu.getAccelX());
    assertEquals(-2.0, imu.getAccelY());
    assertEquals(-3.0, imu.getAccelZ());

    assertEquals(1.234, imu.getYawRadians());
    var rotation = new Rotation3d(1, 2, 3);
    assertEquals(rotation, imu.getRotation3d());
    imu.resetYaw();
    assertEquals(0, imu.getYawRadians());
    OnboardIMUSim.setYaw(2);
    assertEquals(0.766, imu.getRotation2d().getRadians(), 1e-9);
    assertEquals(3, imu.getAngleZ());
    assertEquals(rotation, imu.getRotation3d());
  }

  @Test
  void testSetYawTrim() {
    OnboardIMU imu = new OnboardIMU(OnboardIMU.MountOrientation.FLAT);
    OnboardIMUSim.setYawTrim(0.0);

    DoubleCallback callback = new DoubleCallback();
    try (CallbackStore cb = OnboardIMUSim.registerYawTrimCallback(callback, false)) {
      imu.setYawTrim(0.05);
      assertTrue(callback.wasTriggered());
      assertEquals(0.05, callback.getSetValue());
      assertEquals(0.05, OnboardIMUSim.getYawTrim());

      imu.setYawTrim(Degrees.of(1.5));
      assertEquals(Math.toRadians(1.5), OnboardIMUSim.getYawTrim(), 1e-9);

      assertThrows(UncleanStatusException.class, () -> imu.setYawTrim(Double.NaN));
      assertThrows(UncleanStatusException.class, () -> imu.setYawTrim(Double.POSITIVE_INFINITY));
      assertEquals(Math.toRadians(1.5), OnboardIMUSim.getYawTrim(), 1e-9);
    }
  }

  @Test
  void testTelemetry() {
    TelemetryRegistry.reset();
    try (MockTelemetryBackend mock = new MockTelemetryBackend()) {
      TelemetryRegistry.registerBackend("", mock);

      try {
        OnboardIMU imu = new OnboardIMU(OnboardIMU.MountOrientation.FLAT);
        OnboardIMUSim.setYaw(0.5);
        imu.resetYaw();
        OnboardIMUSim.setYaw(0.5 + Math.PI / 2);

        Telemetry.log("imu", imu);

        assertEquals("Gyro", mock.getLastValue("/imu/.type", LogStringValue.class).value());
        assertEquals(90.0, mock.getLastValue("/imu/Value", Double.class), 1e-9);
        assertTrue(
            mock.getActions().stream()
                .anyMatch(
                    action ->
                        "/imu/Value".equals(action.path())
                            && new SetPropertyValue("unit", "\"deg\"").equals(action.value())));
      } finally {
        OnboardIMUSim.setYaw(0.0);
        TelemetryRegistry.reset();
      }
    }
  }
}
