// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.framework;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.fail;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.jupiter.api.AfterEach;
import org.junit.jupiter.api.BeforeEach;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.parallel.ResourceLock;
import org.wpilib.driverstation.RobotState;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.OpModeOption;
import org.wpilib.hardware.hal.RobotMode;
import org.wpilib.opmode.OpMode;
import org.wpilib.simulation.DriverStationSim;
import org.wpilib.simulation.SimHooks;
import org.wpilib.util.Color;

@ResourceLock("timing")
class OpModeRobotTest {
  static final double PERIOD = 0.02;

  @SuppressWarnings("PMD.PublicFieldNamingConvention")
  public static class MockOpMode implements OpMode {
    public final AtomicInteger m_disabledPeriodicCount = new AtomicInteger(0);
    public final AtomicInteger m_startCount = new AtomicInteger(0);
    public final AtomicInteger m_periodicCount = new AtomicInteger(0);
    public final AtomicInteger m_endCount = new AtomicInteger(0);
    public final AtomicInteger m_closeCount = new AtomicInteger(0);

    MockOpMode() {}

    @Override
    public void close() {
      m_closeCount.incrementAndGet();
    }

    @Override
    public void disabledPeriodic() {
      m_disabledPeriodicCount.incrementAndGet();
    }

    @Override
    public void start() {
      m_startCount.incrementAndGet();
    }

    @Override
    public void periodic() {
      m_periodicCount.incrementAndGet();
    }

    @Override
    public void end() {
      m_endCount.incrementAndGet();
    }
  }

  public static class OneArgOpMode implements OpMode {
    @SuppressWarnings("unused")
    OneArgOpMode(MockRobot robot) {}
  }

  @SuppressWarnings("PMD.PublicFieldNamingConvention")
  static class MockRobot extends OpModeRobot {
    public final AtomicInteger m_driverStationConnectedCount = new AtomicInteger(0);
    public final AtomicInteger m_nonePeriodicCount = new AtomicInteger(0);
    public final AtomicInteger m_robotPeriodicCount = new AtomicInteger(0);
    public final AtomicInteger m_disabledStartCount = new AtomicInteger(0);
    public final AtomicInteger m_disabledPeriodicCount = new AtomicInteger(0);
    public final AtomicInteger m_disabledEndCount = new AtomicInteger(0);

    MockRobot() {
      super();
    }

    @Override
    public void disabledStart() {
      m_disabledStartCount.incrementAndGet();
    }

    @Override
    public void disabledPeriodic() {
      m_disabledPeriodicCount.incrementAndGet();
    }

    @Override
    public void disabledEnd() {
      m_disabledEndCount.incrementAndGet();
    }

    @Override
    public void driverStationConnected() {
      m_driverStationConnectedCount.incrementAndGet();
    }

    @Override
    public void nonePeriodic() {
      m_nonePeriodicCount.incrementAndGet();
    }

    @Override
    public void robotPeriodic() {
      m_robotPeriodicCount.incrementAndGet();
    }
  }

  /** Robot with a single teleop MockOpMode that exposes the most recently created instance. */
  static class SingleOpModeRobot extends MockRobot {
    volatile MockOpMode m_opMode;

    SingleOpModeRobot() {
      addOpMode(
          RobotMode.TELEOPERATED,
          "MockOpMode",
          () -> {
            m_opMode = new MockOpMode();
            return m_opMode;
          });
      publishOpModes();
    }
  }

  private static long getOnlyOpModeId() {
    var options = DriverStationSim.getOpModeOptions();
    assertEquals(1, options.length);
    return options[0].id;
  }

  @BeforeEach
  void setUp() {
    HAL.initialize();
    SimHooks.pauseTiming();
    SimHooks.setProgramStarted(false);
    DriverStationSim.resetData();
  }

  @AfterEach
  void tearDown() {
    RobotState.clearOpModes();
    SimHooks.resumeTiming();
  }

  @AfterEach
  @SuppressWarnings("PMD.AvoidAccessibilityAlteration")
  void resetUserProgramFlag() throws ReflectiveOperationException {
    var field = RobotState.class.getDeclaredField("m_userProgramStarted");
    field.setAccessible(true);
    field.set(null, false);
  }

  @Test
  void addOpMode() {
    class MyMockRobot extends MockRobot {
      MyMockRobot() {
        addOpMode(
            RobotMode.AUTONOMOUS,
            "NoArgOpMode-Auto",
            "Group",
            "Description",
            Color.WHITE,
            Color.BLACK,
            MockOpMode::new);
        addOpMode(
            RobotMode.UTILITY,
            "OneArgOpMode-Test",
            "Group",
            "Description",
            Color.WHITE,
            Color.BLACK,
            () -> new OneArgOpMode(this));
        addOpMode(RobotMode.TELEOPERATED, "NoArgOpMode", MockOpMode::new);
        addOpMode(RobotMode.TELEOPERATED, "OneArgOpMode", () -> new OneArgOpMode(this));
        publishOpModes();
      }
    }

    final MyMockRobot robot = new MyMockRobot();

    var options = Arrays.asList(DriverStationSim.getOpModeOptions());
    assertEquals(4, options.size());

    int[] indexes = {-1, -1, -1, -1};
    for (int i = 0; i < options.size(); i++) {
      String name = options.get(i).name;
      switch (name) {
        case "NoArgOpMode-Auto" -> indexes[0] = i;
        case "OneArgOpMode-Test" -> indexes[1] = i;
        case "NoArgOpMode" -> indexes[2] = i;
        case "OneArgOpMode" -> indexes[3] = i;
        default -> fail("Unexpected op mode: " + name + " at index " + i);
      }
    }

    int i = indexes[0];
    assertNotEquals(-1, i);
    assertEquals("Group", options.get(i).group);
    assertEquals("Description", options.get(i).description);
    assertEquals(0xffffff, options.get(i).textColor);
    assertEquals(0x000000, options.get(i).backgroundColor);

    i = indexes[1];
    assertNotEquals(-1, i);
    assertEquals("Group", options.get(i).group);
    assertEquals("Description", options.get(i).description);
    assertEquals(0xffffff, options.get(i).textColor);
    assertEquals(0x000000, options.get(i).backgroundColor);

    i = indexes[2];
    assertNotEquals(-1, i);
    assertEquals("", options.get(i).group);
    assertEquals("", options.get(i).description);
    assertEquals(-1, options.get(i).textColor);
    assertEquals(-1, options.get(i).backgroundColor);

    i = indexes[3];
    assertNotEquals(-1, i);
    assertEquals("", options.get(i).group);
    assertEquals("", options.get(i).description);
    assertEquals(-1, options.get(i).textColor);
    assertEquals(-1, options.get(i).backgroundColor);

    robot.close();
  }

  @Test
  void clearOpModes() {
    class MyMockRobot extends MockRobot {
      MyMockRobot() {
        addOpMode(RobotMode.TELEOPERATED, "NoArgOpMode", MockOpMode::new);
        addOpMode(RobotMode.TELEOPERATED, "OneArgOpMode", () -> new OneArgOpMode(this));
        publishOpModes();
      }
    }

    MyMockRobot robot = new MyMockRobot();

    robot.clearOpModes();
    var options = DriverStationSim.getOpModeOptions();
    assertEquals(0, options.length);

    robot.close();
  }

  @Test
  void removeOpMode() {
    class MyMockRobot extends MockRobot {
      MyMockRobot() {
        addOpMode(RobotMode.TELEOPERATED, "NoArgOpMode", MockOpMode::new);
        addOpMode(RobotMode.TELEOPERATED, "OneArgOpMode", () -> new OneArgOpMode(this));
        publishOpModes();
      }
    }

    MyMockRobot robot = new MyMockRobot();

    robot.removeOpMode(RobotMode.TELEOPERATED, "NoArgOpMode");
    robot.publishOpModes();
    var options = DriverStationSim.getOpModeOptions();
    assertEquals(1, options.length);
    assertEquals("OneArgOpMode", options[0].name);

    robot.close();
  }

  @Test
  void nonePeriodic() throws InterruptedException {
    class MyMockRobot extends MockRobot {
      MyMockRobot() {
        addOpMode(RobotMode.TELEOPERATED, "NoArgOpMode", MockOpMode::new);
        addOpMode(RobotMode.TELEOPERATED, "OneArgOpMode", () -> new OneArgOpMode(this));
        publishOpModes();
      }
    }

    MyMockRobot robot = new MyMockRobot();

    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    // Time step to get periodic calls on 20 ms robot loop
    SimHooks.stepTiming(0.11); // 110ms
    assertEquals(5, robot.m_nonePeriodicCount.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void robotPeriodic() throws InterruptedException {
    class MyMockRobot extends MockRobot {
      MyMockRobot() {
        addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
        publishOpModes();
      }
    }

    MyMockRobot robot = new MyMockRobot();

    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    // RobotPeriodic should be called regardless of state
    assertEquals(0, robot.m_robotPeriodicCount.get());

    // Step timing to allow callbacks to execute
    SimHooks.stepTiming(PERIOD);
    assertEquals(1, robot.m_robotPeriodicCount.get());

    // Additional time steps should continue calling robotPeriodic
    SimHooks.stepTiming(PERIOD);
    assertEquals(2, robot.m_robotPeriodicCount.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void disabledOnStartup() throws InterruptedException {
    MockRobot robot = new MockRobot();

    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    DriverStationSim.setEnabled(false);
    DriverStationSim.notifyNewData();

    assertEquals(0, robot.m_disabledStartCount.get());
    assertEquals(0, robot.m_disabledPeriodicCount.get());

    // disabledStart and disabledPeriodic both run on the first loop
    SimHooks.stepTiming(PERIOD);
    assertEquals(1, robot.m_disabledStartCount.get());
    assertEquals(1, robot.m_disabledPeriodicCount.get());
    assertEquals(0, robot.m_disabledEndCount.get());

    SimHooks.stepTiming(PERIOD);
    assertEquals(1, robot.m_disabledStartCount.get());
    assertEquals(2, robot.m_disabledPeriodicCount.get());
    assertEquals(0, robot.m_disabledEndCount.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void opModeLifecycle() throws InterruptedException {
    SingleOpModeRobot robot = new SingleOpModeRobot();

    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    DriverStationSim.setDsAttached(true);
    DriverStationSim.setEnabled(false);
    DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
    DriverStationSim.setOpMode(getOnlyOpModeId());
    DriverStationSim.notifyNewData();

    // First loop: opmode is created and both disabled periodics run once
    SimHooks.stepTiming(PERIOD);
    MockOpMode opMode = robot.m_opMode;
    assertNotNull(opMode);
    assertEquals(1, robot.m_disabledStartCount.get());
    assertEquals(1, robot.m_disabledPeriodicCount.get());
    assertEquals(1, opMode.m_disabledPeriodicCount.get());
    assertEquals(0, opMode.m_startCount.get());

    SimHooks.stepTiming(PERIOD);
    assertEquals(1, robot.m_disabledStartCount.get());
    assertEquals(2, robot.m_disabledPeriodicCount.get());
    assertEquals(2, opMode.m_disabledPeriodicCount.get());

    // Enable: disabledEnd runs and the opmode starts
    DriverStationSim.setEnabled(true);
    DriverStationSim.notifyNewData();
    SimHooks.stepTiming(PERIOD);
    assertEquals(1, robot.m_disabledEndCount.get());
    assertEquals(2, robot.m_disabledPeriodicCount.get());
    assertEquals(2, opMode.m_disabledPeriodicCount.get());
    assertEquals(1, opMode.m_startCount.get());
    assertEquals(0, opMode.m_endCount.get());

    // Disable: the opmode ends and is closed, and disabledStart runs again
    DriverStationSim.setEnabled(false);
    DriverStationSim.notifyNewData();
    SimHooks.stepTiming(PERIOD);
    assertEquals(1, opMode.m_endCount.get());
    assertEquals(1, opMode.m_closeCount.get());
    assertEquals(2, robot.m_disabledStartCount.get());
    assertEquals(3, robot.m_disabledPeriodicCount.get());
    assertEquals(1, robot.m_disabledEndCount.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  // Invoke one loop directly to verify ordering independently of the callback scheduler.
  @SuppressWarnings("PMD.AvoidAccessibilityAlteration")
  void enabledLoopOrder() throws Exception {
    var calls = new ArrayList<String>();
    try (var robot =
        new MockRobot() {
          @Override
          public void enabledPeriodic() {
            calls.add("enabled");
          }

          @Override
          public void robotPeriodic() {
            calls.add("robot");
          }

          @Override
          public void simulationPeriodic() {
            calls.add("simulation");
          }
        }) {
      robot.addOpMode(
          RobotMode.TELEOPERATED,
          "ordered",
          () ->
              new MockOpMode() {
                @Override
                public void start() {
                  calls.add("start");
                }

                @Override
                public void periodic() {
                  calls.add("periodic");
                }
              });
      robot.publishOpModes();
      var loop = OpModeRobot.class.getDeclaredMethod("loopFunc");
      loop.setAccessible(true);
      DriverStationSim.setDsAttached(true);
      DriverStationSim.setEnabled(true);
      DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
      DriverStationSim.notifyNewData();
      loop.invoke(robot);
      assertEquals(Arrays.asList("robot", "simulation"), calls);
      calls.clear();
      DriverStationSim.setOpMode(getOnlyOpModeId());
      DriverStationSim.notifyNewData();
      loop.invoke(robot);
      assertEquals(Arrays.asList("start", "enabled", "periodic", "robot", "simulation"), calls);
      calls.clear();
      loop.invoke(robot);
      assertEquals(Arrays.asList("enabled", "periodic", "robot", "simulation"), calls);
    }
  }

  @Test
  void opModeCreatedWhileEnabled() throws InterruptedException {
    SingleOpModeRobot robot = new SingleOpModeRobot();

    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    DriverStationSim.setDsAttached(true);
    DriverStationSim.setEnabled(true);
    DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
    DriverStationSim.setOpMode(getOnlyOpModeId());
    DriverStationSim.notifyNewData();

    // Opmode gets one disabledPeriodic call, then starts on the same loop; the robot's disabled
    // functions do not run
    SimHooks.stepTiming(PERIOD);
    MockOpMode opMode = robot.m_opMode;
    assertNotNull(opMode);
    assertEquals(1, opMode.m_disabledPeriodicCount.get());
    assertEquals(1, opMode.m_startCount.get());
    assertEquals(0, robot.m_disabledStartCount.get());
    assertEquals(0, robot.m_disabledPeriodicCount.get());
    assertEquals(0, robot.m_disabledEndCount.get());

    // No further disabledPeriodic calls while enabled
    SimHooks.stepTiming(PERIOD);
    assertEquals(1, opMode.m_disabledPeriodicCount.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void teleopCreatedWhileEnabledAfterAutoWithFms() throws InterruptedException {
    // Under FMS the teleoperated opmode is selected while the robot stays enabled after auto ends
    MockOpMode[] opModes = new MockOpMode[2];
    final MockRobot robot = new MockRobot();
    robot.addOpMode(
        RobotMode.AUTONOMOUS,
        "Auto",
        () -> {
          opModes[0] = new MockOpMode();
          return opModes[0];
        });
    robot.addOpMode(
        RobotMode.TELEOPERATED,
        "Teleop",
        () -> {
          opModes[1] = new MockOpMode();
          return opModes[1];
        });
    robot.publishOpModes();

    long autoId = -1;
    long teleopId = -1;
    for (var option : DriverStationSim.getOpModeOptions()) {
      if ("Auto".equals(option.name)) {
        autoId = option.id;
      } else if ("Teleop".equals(option.name)) {
        teleopId = option.id;
      }
    }
    assertNotEquals(-1, autoId);
    assertNotEquals(-1, teleopId);

    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    DriverStationSim.setDsAttached(true);
    DriverStationSim.setFmsAttached(true);
    DriverStationSim.setEnabled(false);
    DriverStationSim.setRobotMode(RobotMode.AUTONOMOUS);
    DriverStationSim.setOpMode(autoId);
    DriverStationSim.notifyNewData();
    SimHooks.stepTiming(PERIOD);

    DriverStationSim.setEnabled(true);
    DriverStationSim.notifyNewData();
    SimHooks.stepTiming(PERIOD);
    MockOpMode auto = opModes[0];
    assertNotNull(auto);
    assertEquals(1, auto.m_startCount.get());
    assertNull(opModes[1]);

    // Auto ends and teleop is selected without the robot ever being disabled
    DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
    DriverStationSim.setOpMode(teleopId);
    DriverStationSim.notifyNewData();
    SimHooks.stepTiming(PERIOD);
    assertEquals(1, auto.m_endCount.get());
    assertEquals(1, auto.m_closeCount.get());
    MockOpMode teleop = opModes[1];
    assertNotNull(teleop);
    assertEquals(1, teleop.m_disabledPeriodicCount.get());
    assertEquals(1, teleop.m_startCount.get());
    // Only the single disabled loop before the first enable ran the robot's disabledPeriodic
    assertEquals(1, robot.m_disabledPeriodicCount.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  /**
   * Registers handlers for all four events that append {@code "<tag>:<event>:<opModeName>"} to a
   * shared log.
   *
   * @return the IDs of the four registrations
   */
  private static List<Integer> addLoggingListeners(MockRobot robot, String tag, List<String> log) {
    return List.of(
        robot.addOpModeSelectListener((name, opMode) -> log.add(tag + ":select:" + name)),
        robot.addOpModeStartListener((name, opMode) -> log.add(tag + ":start:" + name)),
        robot.addOpModeStopListener((name, opMode) -> log.add(tag + ":stop:" + name)),
        robot.addOpModeCloseListener((name, opMode) -> log.add(tag + ":close:" + name)));
  }

  private static void selectTeleop(String name, boolean enabled) {
    DriverStationSim.setRobotMode(RobotMode.TELEOPERATED);
    DriverStationSim.setOpMode(OpModeOption.makeId(RobotMode.TELEOPERATED, name.hashCode()));
    DriverStationSim.setEnabled(enabled);
    DriverStationSim.notifyNewData();
  }

  @Test
  void listenerLifecycleEvents() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
    robot.publishOpModes();
    addLoggingListeners(robot, "A", log);

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    // Selected while disabled: only select fires
    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("A:select:TestOpMode"), log);

    // Enabled: start fires
    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("A:select:TestOpMode", "A:start:TestOpMode"), log);

    // Disabled: stop then close fire
    log.clear();
    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("A:stop:TestOpMode", "A:close:TestOpMode"), log.subList(0, 2));

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void listenerOrdering() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
    robot.publishOpModes();
    addLoggingListeners(robot, "A", log);
    addLoggingListeners(robot, "B", log);

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);
    // Select and start run in registration order
    assertEquals(
        List.of(
            "A:select:TestOpMode",
            "B:select:TestOpMode",
            "A:start:TestOpMode",
            "B:start:TestOpMode"),
        log);

    log.clear();
    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);
    // Stop and close run in reverse registration order
    assertEquals(
        List.of(
            "B:stop:TestOpMode", "A:stop:TestOpMode", "B:close:TestOpMode", "A:close:TestOpMode"),
        log.subList(0, 4));

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void removeListener() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
    robot.publishOpModes();
    List<Integer> removed = addLoggingListeners(robot, "removed", log);
    addLoggingListeners(robot, "kept", log);
    removed.forEach(robot::removeListener);

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("kept:select:TestOpMode", "kept:start:TestOpMode"), log);

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void selectListenerNotifyImmediately() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
    robot.publishOpModes();

    // Nothing selected yet: no immediate call, but later selections are still delivered
    robot.addOpModeSelectListener((name, opMode) -> log.add("early:" + name), true);
    assertEquals(List.of(), log);

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("early:TestOpMode"), log);

    // Already selected: notifyImmediately fires during registration; the default does not
    log.clear();
    robot.addOpModeSelectListener((name, opMode) -> log.add("immediate:" + name), true);
    robot.addOpModeSelectListener((name, opMode) -> log.add("deferred:" + name), false);
    robot.addOpModeSelectListener((name, opMode) -> log.add("default:" + name));
    assertEquals(List.of("immediate:TestOpMode"), log);

    // The same selection is not delivered again on later loops
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("immediate:TestOpMode"), log);

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void startListenerNotifyImmediately() throws InterruptedException {
    MockRobot robot = new MockRobot();
    robot.addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
    robot.publishOpModes();

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    List<String> log = new CopyOnWriteArrayList<>();

    // Selected but not started: no immediate call; delivered once the opmode starts
    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);
    robot.addOpModeStartListener((name, opMode) -> log.add("selected:" + name), true);
    assertEquals(List.of(), log);

    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("selected:TestOpMode"), log);

    // Already started: notifyImmediately fires during registration; the default does not
    log.clear();
    robot.addOpModeStartListener((name, opMode) -> log.add("immediate:" + name), true);
    robot.addOpModeStartListener((name, opMode) -> log.add("default:" + name));
    assertEquals(List.of("immediate:TestOpMode"), log);

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void startListenerNotifyImmediatelyInsideStart() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(
        RobotMode.TELEOPERATED,
        "TestOpMode",
        () ->
            new OpMode() {
              @Override
              public void start() {
                log.add("start:begin");
                robot.addOpModeStartListener((name, opMode) -> log.add("listener:" + name), true);
                log.add("start:end");
              }
            });
    robot.publishOpModes();

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);
    assertEquals(List.of("start:begin", "start:end", "listener:TestOpMode"), log);

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void selectListenerNotifyImmediatelyDuringExtraDisabledPeriodic() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(
        RobotMode.TELEOPERATED,
        "TestOpMode",
        () ->
            new OpMode() {
              @Override
              public void disabledPeriodic() {
                log.add("disabledPeriodic:begin");
                robot.addOpModeSelectListener((name, opMode) -> log.add("listener:" + name), true);
                log.add("disabledPeriodic:end");
              }
            });
    robot.publishOpModes();

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    // Select while already enabled to trigger the extra disabledPeriodic() call
    // before select listeners are dispatched.
    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);
    assertEquals(
        List.of("disabledPeriodic:begin", "disabledPeriodic:end", "listener:TestOpMode"), log);

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }

  @Test
  void listenerNotifyImmediatelyThrowsRemovesListener() throws InterruptedException {
    List<String> log = new CopyOnWriteArrayList<>();
    MockRobot robot = new MockRobot();
    robot.addOpMode(RobotMode.TELEOPERATED, "TestOpMode", MockOpMode::new);
    robot.publishOpModes();

    DriverStationSim.setDsAttached(true);
    Thread robotThread = new Thread(robot::startCompetition);
    robotThread.start();
    SimHooks.waitForProgramStart();

    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);

    AtomicInteger selectCalls = new AtomicInteger(0);
    assertThrows(
        RuntimeException.class,
        () ->
            robot.addOpModeSelectListener(
                (name, opMode) -> {
                  if (selectCalls.incrementAndGet() == 1) {
                    throw new RuntimeException("select boom");
                  }
                  log.add("select:" + name);
                },
                true));

    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);

    AtomicInteger startCalls = new AtomicInteger(0);
    assertThrows(
        RuntimeException.class,
        () ->
            robot.addOpModeStartListener(
                (name, opMode) -> {
                  if (startCalls.incrementAndGet() == 1) {
                    throw new RuntimeException("start boom");
                  }
                  log.add("start:" + name);
                },
                true));

    // Cycle disable and re-enable to construct and start a new opmode.
    selectTeleop("TestOpMode", false);
    SimHooks.stepTiming(PERIOD);
    selectTeleop("TestOpMode", true);
    SimHooks.stepTiming(PERIOD);

    assertEquals(List.of(), log);
    assertEquals(1, selectCalls.get());
    assertEquals(1, startCalls.get());

    robot.endCompetition();
    robotThread.join();
    robot.close();
  }
}
