// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.motor;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;

import org.junit.jupiter.api.BeforeAll;
import org.junit.jupiter.api.Test;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.A301FirmwareVersion;
import org.wpilib.hardware.hal.A301JNI;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.util.AllocationException;
import org.wpilib.simulation.DriverStationSim;

class A301Test {
  @BeforeAll
  static void initializeHal() {
    HAL.initialize();
  }

  @Test
  void mapsGearboxIds() {
    assertEquals(A301.GearboxRPM.RPM_200, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_200));
    assertEquals(A301.GearboxRPM.RPM_500, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_500));
    assertEquals(A301.GearboxRPM.RPM_1500, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_1500));
    assertEquals(A301.GearboxRPM.RPM_5000, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_5000));
    assertEquals(A301.GearboxRPM.UNKNOWN, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_UNKNOWN));
    assertEquals(A301.GearboxRPM.UNKNOWN, A301.GearboxRPM.fromId(15));
  }

  @Test
  void resetsSimulatedStatusPeriods() {
    try (var motor = new A301(CANPort.CAN_S0)) {
      motor.busVoltagePeriodMs(0);
      assertEquals(0, motor.getAppliedOutputPeriodMs());
      assertEquals(A301Error.SUCCESS, motor.resetSafeParameters());
      assertEquals(10, motor.getBusVoltagePeriodMs());
      motor.faultsPeriodMs(2000);
      assertEquals(1000, motor.getWarningsPeriodMs());
      assertEquals(A301Error.SUCCESS, motor.completeFactoryReset());
      assertEquals(50, motor.getFaultsPeriodMs());
    }
  }

  @Test
  void formatsReleaseAndPrereleaseFirmware() {
    var release = new A301FirmwareVersion(27, 1, 42, 0, 2, 0x1b01002a);
    var prerelease = new A301FirmwareVersion(27, 1, 42, 11, 2, 0x1b01002a);
    assertEquals("v27.1.42", A301.formatFirmwareVersion(release));
    assertEquals("v27.1.42 11 Debug Build", A301.formatFirmwareVersion(prerelease));
  }

  @Test
  void releasesMotioncoreDeviceOnClose() {
    try (var motor = new A301(CANPort.CAN_D19)) {
      assertEquals(24, motor.getBusId());
      assertEquals(A301.DEFAULT_DEVICE_ID, motor.getDeviceId());
      assertThrows(AllocationException.class, () -> new A301(CANPort.CAN_D19));
    }
    try (var reopened = new A301(CANPort.CAN_D19)) {
      assertEquals(A301.DEFAULT_DEVICE_ID, reopened.getDeviceId());
    }
  }

  @Test
  void rejectsASetpointDelayedPastCloseAndReopen() {
    // Simulate a setter paused after the Java closed check but before JNI.
    int oldHandle = A301JNI.initialize(CANPort.CAN_S0.value, 3);
    A301JNI.free(oldHandle);
    try (var replacement = new A301(CANPort.CAN_S0, 7)) {
      int status = A301JNI.setSetpoint(oldHandle, 80.0, A301JNI.CONTROL_TYPE_VELOCITY, 0.0);
      assertEquals(A301Error.HAL_ERROR, A301Error.fromHalStatus(status));
      assertEquals(A301Error.SUCCESS, replacement.setVelocity(0.0));
    }
  }

  @Test
  void throttleIsIsolatedByControllerAndClearedOnReopen() {
    try (var first = new A301(CANPort.CAN_S0, 31);
        var second = new A301(CANPort.CAN_S1, 31)) {
      first.setThrottle(0.25);
      second.setVoltage(6.0);
      assertEquals(0.25, first.getThrottle());
      assertEquals(0.5, second.getThrottle());
    }
    try (var reopened = new A301(CANPort.CAN_S0, 31)) {
      assertEquals(0.0, reopened.getThrottle());
    }
  }

  @Test
  void rejectedCommandsPreserveTheLastAcceptedThrottle() {
    // The void setters report the deliberately invalid inputs to the driver station.
    DriverStationSim.setSendError(false);
    try (var motor = new A301(CANPort.CAN_S0, 31)) {
      motor.setThrottle(0.25);
      motor.setVoltage(Double.NaN);
      assertEquals(0.25, motor.getThrottle());
      motor.setVoltage(6.0);
      motor.setThrottle(Double.POSITIVE_INFINITY);
      assertEquals(0.5, motor.getThrottle());
      assertEquals(A301Error.PARAM_INVALID, motor.setCurrent(Double.MAX_VALUE));
      assertEquals(A301Error.PARAM_INVALID, motor.setAbsolutePositionWithSpeed(0.25, 1e-55));
    } finally {
      DriverStationSim.setSendError(true);
    }
  }

  @Test
  void controlsA301ThroughHighLevelApi() {
    A301 a301 = new A301(CANPort.CAN_S0, 31);
    assertEquals(0, a301.getBusId());
    assertEquals(31, a301.getDeviceId());
    assertFalse(a301.isConnected());

    a301.setThrottle(0.25);
    assertEquals(0.25, a301.getThrottle());
    a301.setVoltage(6.0);
    assertEquals(0.5, a301.getThrottle());

    assertEquals(A301Error.SUCCESS, a301.setVelocity(125.0));
    assertEquals(A301Error.SUCCESS, a301.setRelativePosition(3.0));
    assertEquals(A301Error.SUCCESS, a301.setRelativePositionWithSpeed(3.0, 50.0));
    assertEquals(A301Error.SUCCESS, a301.setAbsolutePosition(0.25));
    assertEquals(A301Error.SUCCESS, a301.setAbsolutePositionWithSpeed(0.25, 50.0));
    assertEquals(A301Error.SUCCESS, a301.setCurrent(10.0));
    assertEquals(A301Error.SUCCESS, a301.setRelativeEncoderPosition(2.0));
    assertEquals(A301Error.SUCCESS, a301.setAbsoluteEncoderPosition(0.1));
    assertEquals(A301Error.SUCCESS, a301.setIdleMode(A301.IdleMode.BRAKE));
    assertEquals(A301Error.SUCCESS, a301.enableAbsolutePositionContinuousInput());
    assertEquals(A301Error.SUCCESS, a301.disableAbsolutePositionContinuousInput());
    assertEquals(A301Error.SUCCESS, a301.clearFaults());

    a301.setInverted(true);
    assertEquals(0.5, a301.getThrottle());
    assertEquals(A301Error.SUCCESS, a301.setAbsoluteEncoderRangeOffset(0.25));
    assertEquals(A301Error.PARAM_INVALID, a301.setAbsoluteEncoderRangeOffset(0.75));

    A301StatusSignal<Double> voltage = a301.getBusVoltage();
    assertFalse(voltage.isValid());
    assertEquals(A301Error.TIMEOUT, voltage.getError());
    assertEquals(A301Error.TIMEOUT, a301.getFaults().getError());

    a301.stopMotor();
    assertEquals(0.0, a301.getThrottle());
    a301.close();
    a301.close();
    assertThrows(IllegalStateException.class, a301::isConnected);
    assertThrows(IllegalStateException.class, a301::getThrottle);
    assertThrows(IllegalStateException.class, a301::stopMotor);
    assertThrows(IllegalStateException.class, a301::resetSafeParameters);
    assertThrows(IllegalStateException.class, a301::completeFactoryReset);
  }
}
