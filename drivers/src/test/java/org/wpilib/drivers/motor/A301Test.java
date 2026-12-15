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

class A301Test {
  @BeforeAll
  static void initializeHal() {
    HAL.initialize();
  }

  @Test
  void mapsUnrecognizedGearboxesToUnknown() {
    assertEquals(A301.GearboxRPM.RPM_215, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_215));
    assertEquals(A301.GearboxRPM.RPM_500, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_500));
    assertEquals(A301.GearboxRPM.UNKNOWN, A301.GearboxRPM.fromId(A301JNI.GEARBOX_RPM_UNKNOWN));
    assertEquals(A301.GearboxRPM.UNKNOWN, A301.GearboxRPM.fromId(15));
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
      assertEquals(A301.kDefaultDeviceId, motor.getDeviceId());
      assertThrows(AllocationException.class, () -> new A301(CANPort.CAN_D19));
    }
    try (var reopened = new A301(CANPort.CAN_D19)) {
      assertEquals(A301.kDefaultDeviceId, reopened.getDeviceId());
    }
  }

  @Test
  void controlsA301ThroughHighLevelApi() {
    A301 a301 = new A301(CANPort.CAN_S0, 31);
    assertEquals(0, a301.getBusId());
    assertEquals(31, a301.getDeviceId());

    a301.setThrottle(0.25);
    assertEquals(0.25, a301.getThrottle());
    a301.setVoltage(6.0);
    assertEquals(0.5, a301.getThrottle());

    assertEquals(A301Error.kOk, a301.setVelocity(125.0));
    assertEquals(A301Error.kOk, a301.setRelativePosition(3.0));
    assertEquals(A301Error.kOk, a301.setRelativePositionWithSpeed(3.0, 50.0));
    assertEquals(A301Error.kOk, a301.setAbsolutePosition(0.25));
    assertEquals(A301Error.kOk, a301.setAbsolutePositionWithSpeed(0.25, 50.0));
    assertEquals(A301Error.kOk, a301.setCurrent(10.0));
    assertEquals(A301Error.kOk, a301.setRelativeEncoderPosition(2.0));
    assertEquals(A301Error.kOk, a301.setAbsoluteEncoderPosition(0.1));
    assertEquals(A301Error.kOk, a301.setIdleMode(A301.IdleMode.BRAKE));
    assertEquals(A301Error.kOk, a301.enableAbsolutePositionContinuousInput());
    assertEquals(A301Error.kOk, a301.disableAbsolutePositionContinuousInput());
    assertEquals(A301Error.kOk, a301.clearFaults());

    a301.setInverted(true);
    assertEquals(0.5, a301.getThrottle());
    assertEquals(A301Error.kOk, a301.setAbsoluteEncoderRangeOffset(0.25));
    assertEquals(A301Error.kParamInvalid, a301.setAbsoluteEncoderRangeOffset(0.75));

    A301StatusSignal<Double> voltage = a301.getBusVoltage();
    assertFalse(voltage.isValid());
    assertEquals(A301Error.kTimeout, voltage.getError());
    assertEquals(A301Error.kTimeout, a301.getFaults().getError());

    a301.setThrottle(0.0);
    assertEquals(0.0, a301.getThrottle());
    a301.close();
    a301.close();
    assertThrows(IllegalStateException.class, a301::getThrottle);
  }
}
