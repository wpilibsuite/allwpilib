// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.simulation;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.bus.CANBusMode;
import org.wpilib.hardware.bus.CANPort;
import org.wpilib.hardware.hal.util.UncleanStatusException;
import org.wpilib.simulation.testutils.BooleanCallback;
import org.wpilib.simulation.testutils.DoubleCallback;
import org.wpilib.simulation.testutils.EnumCallback;
import org.wpilib.simulation.testutils.IntCallback;
import org.wpilib.system.RobotController;

class SystemcoreSimTest {
  @Test
  void testSetVin() {
    SystemcoreSim.resetData();

    DoubleCallback voltageCallback = new DoubleCallback();
    try (CallbackStore voltageCb =
        SystemcoreSim.registerVInVoltageCallback(voltageCallback, false)) {
      final double TEST_VOLTAGE = 1.91;

      SystemcoreSim.setVInVoltage(TEST_VOLTAGE);
      assertTrue(voltageCallback.wasTriggered());
      assertEquals(TEST_VOLTAGE, voltageCallback.getSetValue());
      assertEquals(TEST_VOLTAGE, SystemcoreSim.getVInVoltage());
      assertEquals(TEST_VOLTAGE, RobotController.getBatteryVoltage());
    }
  }

  @Test
  void testSetBrownout() {
    SystemcoreSim.resetData();

    DoubleCallback brownoutVoltageCallback = new DoubleCallback();
    DoubleCallback recoveryVoltageCallback = new DoubleCallback();
    double[] recoveryVoltageDuringBrownoutCallback = {0.0};
    double[] brownoutVoltageDuringRecoveryCallback = {0.0};
    try (CallbackStore brownoutVoltageCb =
            SystemcoreSim.registerBrownoutVoltageCallback(brownoutVoltageCallback, false);
        CallbackStore recoveryVoltageCb =
            SystemcoreSim.registerBrownoutRecoveryVoltageCallback(recoveryVoltageCallback, false);
        CallbackStore brownoutConsistencyCb =
            SystemcoreSim.registerBrownoutVoltageCallback(
                (name, value) ->
                    recoveryVoltageDuringBrownoutCallback[0] =
                        SystemcoreSim.getBrownoutRecoveryVoltage(),
                false);
        CallbackStore recoveryConsistencyCb =
            SystemcoreSim.registerBrownoutRecoveryVoltageCallback(
                (name, value) ->
                    brownoutVoltageDuringRecoveryCallback[0] = SystemcoreSim.getBrownoutVoltage(),
                false)) {
      final double REQUESTED_BROWNOUT_VOLTAGE = 7.5004;
      final double REQUESTED_RECOVERY_VOLTAGE = 8.0003;
      final double EXPECTED_BROWNOUT_VOLTAGE = 7.5;
      final double EXPECTED_RECOVERY_VOLTAGE = 8.0;

      RobotController.setBrownoutVoltages(REQUESTED_BROWNOUT_VOLTAGE, REQUESTED_RECOVERY_VOLTAGE);
      assertTrue(brownoutVoltageCallback.wasTriggered());
      assertTrue(recoveryVoltageCallback.wasTriggered());
      assertEquals(EXPECTED_BROWNOUT_VOLTAGE, brownoutVoltageCallback.getSetValue());
      assertEquals(EXPECTED_RECOVERY_VOLTAGE, recoveryVoltageCallback.getSetValue());
      assertEquals(EXPECTED_RECOVERY_VOLTAGE, recoveryVoltageDuringBrownoutCallback[0]);
      assertEquals(EXPECTED_BROWNOUT_VOLTAGE, brownoutVoltageDuringRecoveryCallback[0]);
      assertEquals(EXPECTED_BROWNOUT_VOLTAGE, SystemcoreSim.getBrownoutVoltage());
      assertEquals(EXPECTED_RECOVERY_VOLTAGE, SystemcoreSim.getBrownoutRecoveryVoltage());
    }
  }

  @Test
  void testRejectsInvalidBrownoutThresholds() {
    final double DEFAULT_BROWNOUT_VOLTAGE = 6.75;
    final double DEFAULT_RECOVERY_VOLTAGE = 7.25;
    double[][] invalidPairs = {{4.99, 7.0}, {6.5, 8.51}, {6.5, 6.99}};

    for (double[] pair : invalidPairs) {
      SystemcoreSim.resetData();

      assertThrows(
          UncleanStatusException.class,
          () -> RobotController.setBrownoutVoltages(pair[0], pair[1]));
      assertEquals(DEFAULT_BROWNOUT_VOLTAGE, SystemcoreSim.getBrownoutVoltage());
      assertEquals(DEFAULT_RECOVERY_VOLTAGE, SystemcoreSim.getBrownoutRecoveryVoltage());
    }
  }

  @Test
  void testCANBusMode() {
    SystemcoreSim.resetData();

    EnumCallback modeCallback = new EnumCallback();
    try (CallbackStore modeCb =
        SystemcoreSim.registerCANBusModeCallback(CANPort.CAN_S1, modeCallback, false)) {
      assertEquals(CANBusMode.CLASSIC, RobotController.getCANBusMode(CANPort.CAN_S1));

      RobotController.setCANBusMode(CANPort.CAN_S1, CANBusMode.FD_5M);
      assertTrue(modeCallback.wasTriggered());
      assertEquals(CANBusMode.FD_5M.value, modeCallback.getSetValue().intValue());
      assertEquals(CANBusMode.FD_5M, SystemcoreSim.getCANBusMode(CANPort.CAN_S1));
      assertEquals(CANBusMode.FD_5M, RobotController.getCANBusMode(CANPort.CAN_S1));
      assertEquals(CANBusMode.CLASSIC, RobotController.getCANBusMode(CANPort.CAN_S0));

      SystemcoreSim.setCANBusMode(CANPort.CAN_S1, CANBusMode.OTHER);
      assertEquals(CANBusMode.OTHER, RobotController.getCANBusMode(CANPort.CAN_S1));
    }
  }

  @Test
  void testRejectsInvalidCANBusMode() {
    SystemcoreSim.resetData();

    assertThrows(
        UncleanStatusException.class,
        () -> RobotController.setCANBusMode(CANPort.CAN_S1, CANBusMode.OTHER));
    assertThrows(
        UncleanStatusException.class,
        () -> RobotController.setCANBusMode(CANPort.CAN_D0, CANBusMode.FD_5M));
    assertThrows(UncleanStatusException.class, () -> RobotController.getCANBusMode(CANPort.CAN_D0));
    assertEquals(CANBusMode.UNKNOWN, SystemcoreSim.getCANBusMode(CANPort.CAN_D0));
    assertEquals(CANBusMode.CLASSIC, RobotController.getCANBusMode(CANPort.CAN_S1));
  }

  @Test
  void test3V3() {
    SystemcoreSim.resetData();

    DoubleCallback voltageCallback = new DoubleCallback();
    DoubleCallback currentCallback = new DoubleCallback();
    BooleanCallback activeCallback = new BooleanCallback();
    IntCallback faultCallback = new IntCallback();
    try (CallbackStore voltageCb =
            SystemcoreSim.registerUserVoltage3V3Callback(voltageCallback, false);
        CallbackStore currentCb =
            SystemcoreSim.registerUserCurrent3V3Callback(currentCallback, false);
        CallbackStore activeCb =
            SystemcoreSim.registerUserActive3V3Callback(activeCallback, false);
        CallbackStore faultsCb =
            SystemcoreSim.registerUserFaults3V3Callback(faultCallback, false)) {
      final double TEST_VOLTAGE = 22.9;
      final double TEST_CURRENT = 174;
      final int TEST_FAULTS = 229;

      SystemcoreSim.setUserVoltage3V3(TEST_VOLTAGE);
      assertTrue(voltageCallback.wasTriggered());
      assertEquals(TEST_VOLTAGE, voltageCallback.getSetValue());
      assertEquals(TEST_VOLTAGE, SystemcoreSim.getUserVoltage3V3());
      assertEquals(TEST_VOLTAGE, RobotController.getVoltage3V3());

      SystemcoreSim.setUserCurrent3V3(TEST_CURRENT);
      assertTrue(currentCallback.wasTriggered());
      assertEquals(TEST_CURRENT, currentCallback.getSetValue());
      assertEquals(TEST_CURRENT, SystemcoreSim.getUserCurrent3V3());
      assertEquals(TEST_CURRENT, RobotController.getCurrent3V3());

      SystemcoreSim.setUserActive3V3(false);
      assertTrue(activeCallback.wasTriggered());
      assertFalse(activeCallback.getSetValue());
      assertFalse(SystemcoreSim.getUserActive3V3());
      assertFalse(RobotController.getEnabled3V3());

      SystemcoreSim.setUserFaults3V3(TEST_FAULTS);
      assertTrue(faultCallback.wasTriggered());
      assertEquals(TEST_FAULTS, faultCallback.getSetValue());
      assertEquals(TEST_FAULTS, SystemcoreSim.getUserFaults3V3());
      assertEquals(TEST_FAULTS, RobotController.getFaultCount3V3());
    }
  }

  @Test
  void testCPUTemp() {
    SystemcoreSim.resetData();

    DoubleCallback callback = new DoubleCallback();

    try (CallbackStore cb = SystemcoreSim.registerCPUTempCallback(callback, false)) {
      final double CPU_TEMP = 100.0;

      SystemcoreSim.setCPUTemp(CPU_TEMP);
      assertTrue(callback.wasTriggered());
      assertEquals(CPU_TEMP, callback.getSetValue());
      assertEquals(CPU_TEMP, SystemcoreSim.getCPUTemp());
      assertEquals(CPU_TEMP, RobotController.getCPUTemp());
    }
  }

  @Test
  void testTeamNumber() {
    SystemcoreSim.resetData();

    IntCallback callback = new IntCallback();

    try (CallbackStore cb = SystemcoreSim.registerTeamNumberCallback(callback, false)) {
      final int TEAM_NUMBER = 9999;

      SystemcoreSim.setTeamNumber(TEAM_NUMBER);
      assertTrue(callback.wasTriggered());
      assertEquals(TEAM_NUMBER, callback.getSetValue());
      assertEquals(TEAM_NUMBER, SystemcoreSim.getTeamNumber());
      assertEquals(TEAM_NUMBER, RobotController.getTeamNumber());
    }
  }

  @Test
  void testSerialNumber() {
    SystemcoreSim.resetData();

    final String SERIAL_NUMBER = "Hello";

    SystemcoreSim.setSerialNumber(SERIAL_NUMBER);
    assertEquals(SERIAL_NUMBER, SystemcoreSim.getSerialNumber());
    assertEquals(SERIAL_NUMBER, RobotController.getSerialNumber());

    // Make sure it truncates at 16 characters properly
    final String SERIAL_NUMBER_OVERFLOW = "SerialNumberIsTooLong";
    final String SERIAL_NUMBER_TRUNCATED = SERIAL_NUMBER_OVERFLOW.substring(0, 16);
    SystemcoreSim.setSerialNumber(SERIAL_NUMBER_OVERFLOW);
    assertEquals(SERIAL_NUMBER_TRUNCATED, SystemcoreSim.getSerialNumber());
    assertEquals(SERIAL_NUMBER_TRUNCATED, RobotController.getSerialNumber());
  }
}
