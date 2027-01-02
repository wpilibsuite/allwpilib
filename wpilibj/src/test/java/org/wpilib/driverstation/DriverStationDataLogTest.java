// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.driverstation;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;

import java.io.ByteArrayOutputStream;
import java.lang.reflect.Field;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.parallel.Isolated;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import org.wpilib.datalog.DataLogReader;
import org.wpilib.datalog.DataLogRecord;
import org.wpilib.datalog.DataLogWriter;
import org.wpilib.driverstation.internal.DriverStationBackend;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.RobotMode;
import org.wpilib.simulation.DriverStationSim;

@Isolated("Uses the process-wide DriverStation data log sender")
class DriverStationDataLogTest {
  private Field m_senderField;
  private Object m_previousSender;
  private ByteArrayOutputStream m_data;
  private DataLogWriter m_log;

  @BeforeEach
  @SuppressWarnings("PMD.AvoidAccessibilityAlteration")
  void setUp() throws ReflectiveOperationException {
    HAL.initialize();
    // There is no public stopDataLog(); detach the sender before closing its log.
    m_senderField = DriverStationBackend.class.getDeclaredField("m_dataLogSender");
    m_senderField.setAccessible(true);
    m_previousSender = m_senderField.get(null);
    m_senderField.set(null, null);

    RobotState.clearUserProgramStarted();
    RobotState.clearOpModes();
    DriverStationSim.resetData();
    DriverStationSim.notifyNewData();
    m_data = new ByteArrayOutputStream();
    m_log = new DataLogWriter(m_data);
  }

  @AfterEach
  void tearDown() throws ReflectiveOperationException {
    m_senderField.set(null, null);
    try {
      m_log.close();
      RobotState.clearUserProgramStarted();
      RobotState.clearOpModes();
      DriverStationSim.resetData();
      DriverStationSim.notifyNewData();
    } finally {
      m_senderField.set(null, m_previousSender);
    }
  }

  @ParameterizedTest
  @ValueSource(ints = {60, 61, 62, 63})
  void logsButtonsBeyondGapsInTheAvailabilityMask(int button) {
    DriverStationSim.setJoystickButtonsAvailable(0, 1L | (1L << button));
    DriverStationSim.setJoystickButton(0, 1, true);
    DriverStationSim.setJoystickButton(0, button, true);
    DriverStationSim.notifyNewData();
    DriverStation.startDataLog(m_log, true);

    var expected = new boolean[button + 1];
    expected[button] = true;
    assertArrayEquals(expected, records("DS:joystick0/buttons").getFirst().getBooleanArray());
  }

  @Test
  void clearsUnavailableInputsInJoystickLog() {
    DriverStationSim.setJoystickButtonsAvailable(0, 0x7);
    DriverStationSim.setJoystickAxesAvailable(0, 0x7);
    DriverStationSim.setJoystickPOVsAvailable(0, 0x7);
    DriverStationSim.setJoystickButton(0, 1, true);
    DriverStationSim.setJoystickButton(0, 2, true);
    DriverStationSim.setJoystickAxis(0, 1, 0.75);
    DriverStationSim.setJoystickAxis(0, 2, -0.5);
    DriverStationSim.setJoystickPOV(0, 1, POVDirection.RIGHT);
    DriverStationSim.setJoystickPOV(0, 2, POVDirection.DOWN);
    DriverStationSim.notifyNewData();
    DriverStation.startDataLog(m_log, true);

    DriverStationSim.setJoystickButtonsAvailable(0, 0x5);
    DriverStationSim.setJoystickAxesAvailable(0, 0x5);
    DriverStationSim.setJoystickPOVsAvailable(0, 0x5);
    DriverStationSim.notifyNewData();

    // Changes to unavailable inputs should not produce more records.
    DriverStationSim.setJoystickButton(0, 1, false);
    DriverStationSim.setJoystickAxis(0, 1, 0.25);
    DriverStationSim.setJoystickPOV(0, 1, POVDirection.UP);
    DriverStationSim.notifyNewData();

    var buttons = records("DS:joystick0/buttons");
    var axes = records("DS:joystick0/axes");
    var povs = records("DS:joystick0/povs");
    assertEquals(2, buttons.size());
    assertEquals(2, axes.size());
    assertEquals(2, povs.size());
    assertArrayEquals(new boolean[] {false, true, true}, buttons.getFirst().getBooleanArray());
    assertArrayEquals(new float[] {0, 0.75f, -0.5f}, axes.getFirst().getFloatArray());
    assertArrayEquals(
        new long[] {0, POVDirection.RIGHT.value, POVDirection.DOWN.value},
        povs.getFirst().getIntegerArray());
    assertArrayEquals(new boolean[] {false, false, true}, buttons.getLast().getBooleanArray());
    assertArrayEquals(new float[] {0, 0, -0.5f}, axes.getLast().getFloatArray());
    assertArrayEquals(new long[] {0, 0, POVDirection.DOWN.value}, povs.getLast().getIntegerArray());
  }

  @Test
  void ignoresUnsupportedAxisBits() {
    DriverStation.startDataLog(m_log, true);
    DriverStationSim.setJoystickAxesAvailable(0, 0x1001);
    DriverStationSim.setJoystickAxis(0, 0, 0.5);
    DriverStationSim.notifyNewData();

    var hid = DriverStation.getGenericHID(0);
    assertEquals(1, hid.getAxesAvailable());
    assertEquals(1, hid.getAxesMaximumIndex());
    assertArrayEquals(new float[] {0.5f}, records("DS:joystick0/axes").getLast().getFloatArray());
  }

  private List<DataLogRecord> records(String name) {
    m_log.flush();
    List<DataLogRecord> result = new ArrayList<>();
    int entry = -1;
    for (var record : new DataLogReader(ByteBuffer.wrap(m_data.toByteArray()))) {
      if (record.isStart()) {
        var start = record.getStartData();
        if (name.equals(start.name)) {
          entry = start.entry;
        }
      } else if (record.getEntry() == entry) {
        result.add(record);
      }
    }
    return result;
  }

  @ParameterizedTest
  @ValueSource(booleans = {true, false})
  void logsSelectedOpModeBeforeUserProgramStarts(boolean selectBeforeLogging) {
    long id = RobotState.addOpMode(RobotMode.AUTONOMOUS, "Selected auto");
    if (selectBeforeLogging) {
      selectOpMode(id);
    }

    DriverStation.startDataLog(m_log, false);
    if (!selectBeforeLogging) {
      selectOpMode(id);
    }
    assertEquals("", RobotState.getOpMode());

    RobotState.observeUserProgramStarting();
    DriverStationSim.notifyNewData();
    DriverStationSim.notifyNewData();
    assertEquals(id, RobotState.getOpModeId());
    assertEquals("Selected auto", RobotState.getOpMode());

    assertEquals("Selected auto", records("DS:opMode").getLast().getString());
  }

  private static void selectOpMode(long id) {
    DriverStationSim.setRobotMode(RobotMode.AUTONOMOUS);
    DriverStationSim.setOpMode(id);
    // Also fill the previous-packet cache used by logging before the refactor in
    // https://github.com/wpilibsuite/allwpilib/pull/9148.
    DriverStationSim.notifyNewData();
    DriverStationSim.notifyNewData();
  }
}
