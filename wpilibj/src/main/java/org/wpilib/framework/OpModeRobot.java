// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.framework;

import static org.wpilib.units.Units.Seconds;

import java.io.File;
import java.io.IOException;
import java.lang.reflect.Modifier;
import java.net.JarURLConnection;
import java.net.URISyntaxException;
import java.net.URL;
import java.util.Enumeration;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Optional;
import java.util.Set;
import java.util.function.Supplier;
import java.util.jar.JarEntry;
import java.util.jar.JarFile;
import org.wpilib.driverstation.DriverStationErrors;
import org.wpilib.driverstation.RobotState;
import org.wpilib.driverstation.internal.DriverStationBackend;
import org.wpilib.hardware.hal.ControlWord;
import org.wpilib.hardware.hal.DriverStationJNI;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.NotifierJNI;
import org.wpilib.hardware.hal.RobotMode;
import org.wpilib.internal.PeriodicPriorityQueue;
import org.wpilib.internal.PeriodicPriorityQueue.Callback;
import org.wpilib.networktables.NetworkTableInstance;
import org.wpilib.opmode.Autonomous;
import org.wpilib.opmode.OpMode;
import org.wpilib.opmode.OpModeEventHandler;
import org.wpilib.opmode.PeriodicOpMode;
import org.wpilib.opmode.Teleop;
import org.wpilib.opmode.Utility;
import org.wpilib.system.RobotController;
import org.wpilib.system.Watchdog;
import org.wpilib.tunable.TunableRegistry;
import org.wpilib.units.measure.Frequency;
import org.wpilib.units.measure.Time;
import org.wpilib.util.Alert;
import org.wpilib.util.Color;
import org.wpilib.util.ConstructorMatch;
import org.wpilib.util.UsageReporting;

/**
 * OpModeRobot implements the opmode-based robot program framework.
 *
 * <p>The OpModeRobot class is intended to be subclassed by a user creating a robot program.
 *
 * <p>Classes annotated with {@link Autonomous}, {@link Teleop}, and {@link Utility} in the same
 * package or subpackages as the user's subclass are automatically registered as autonomous, teleop,
 * and utility opmodes respectively.
 *
 * <p>Opmodes are constructed when selected on the driver station. While selected and disabled,
 * {@link PeriodicOpMode#disabledPeriodic()} is called. When enabled, {@link PeriodicOpMode#start()}
 * is called once and {@link PeriodicOpMode#periodic()} runs at the rate from {@link #getPeriod()}.
 * On disable or mode switch while enabled, {@link PeriodicOpMode#end()} is called asynchronously
 * and the opmode is then closed and discarded. When no opmode is selected, {@link #nonePeriodic()}
 * is called. {@link #driverStationConnected()} is called once when the DS first connects.
 *
 * <p>Every period, the robot's loop function runs first, calling these in order:
 *
 * <ol>
 *   <li>{@link #disabledPeriodic()}, only while disabled
 *   <li>{@link PeriodicOpMode#disabledPeriodic()} of the selected opmode, only while disabled
 *   <li>{@link #enabledPeriodic()}, only while enabled with an opmode selected
 *   <li>{@link PeriodicOpMode#periodic()}, only while enabled with an opmode selected
 *   <li>{@link #nonePeriodic()}, only when no opmode is selected
 *   <li>{@link #robotPeriodic()}
 *   <li>{@link #simulationPeriodic()}, only in simulation
 * </ol>
 *
 * <p>On an enabled transition, {@link PeriodicOpMode#start()} runs before {@link
 * #enabledPeriodic()} and the opmode's {@code periodic()} in that same loop. Additional callbacks
 * from {@link #addPeriodic} or the opmode run on their own schedules and do not necessarily run
 * before the first opmode {@code periodic()}. The robot watchdog covers the combined robot and
 * opmode workload in the main loop.
 *
 * <p>One exception to the list above: if an opmode is selected while the robot is already enabled,
 * its {@code disabledPeriodic()} is called once, right after construction and before {@code
 * start()}, even though the robot is not disabled. That call happens before {@link
 * #robotPeriodic()} in that loop.
 */
public abstract class OpModeRobot extends RobotBase {
  private final ControlWord m_word = new ControlWord();

  private record OpModeFactory(String name, Supplier<OpMode> supplier) {}

  private final Map<Long, OpModeFactory> m_opModes = new HashMap<>();

  // Callback system fields (match C++ architecture)
  private final PeriodicPriorityQueue m_callbacks = new PeriodicPriorityQueue();
  private int m_notifier;
  private final double m_period;
  private final long m_startTimeNs;

  // OpMode lifecycle state
  private long m_lastModeId = -1;
  private boolean m_calledDriverStationConnected = false;
  // null until the first loop, so that disabledStart() runs on startup
  private RobotMode m_lastMode;
  private OpMode m_currentOpMode;
  private String m_currentOpModeName;
  private boolean m_currentOpModeStarted;
  private boolean m_selectListenersNotified;
  private boolean m_startListenersNotified;
  private final Set<Callback> m_activeOpModeCallbacks = new HashSet<>();
  private final Watchdog m_watchdog;
  private final Alert m_loopOverrunAlert;
  private final Watchdog m_opModeWatchdog;
  private final Alert m_opModePeriodicOverrunAlert;

  // Keyed by listener ID. IDs only increase, so insertion order is registration order.
  private int m_nextListenerId = 1;
  private final LinkedHashMap<Integer, OpModeEventHandler> m_selectListeners =
      new LinkedHashMap<>();
  private final LinkedHashMap<Integer, OpModeEventHandler> m_startListeners = new LinkedHashMap<>();
  private final LinkedHashMap<Integer, OpModeEventHandler> m_stopListeners = new LinkedHashMap<>();
  private final LinkedHashMap<Integer, OpModeEventHandler> m_closeListeners = new LinkedHashMap<>();

  private static void reportAddOpModeError(Class<?> cls, String message) {
    DriverStationErrors.reportError(
        "Error adding OpMode " + cls.getSimpleName() + ": " + message, false);
  }

  /**
   * Find a public constructor to instantiate the opmode. This constructor can have up to 2
   * parameters. The first parameter (if present) must be assignable from this.getClass(). The
   * second parameter (if present) must be assignable from DriverStationBase. If multiple, first
   * sort by most parameters, then by most specific first, then by most specific second.
   */
  private <T> Optional<ConstructorMatch<T>> findOpModeConstructor(Class<T> cls) {
    Optional<ConstructorMatch<T>> ctor;

    // try 1-parameter constructor with RobotBase parameter
    ctor = ConstructorMatch.findBestConstructor(cls, getClass());
    if (ctor.isPresent()) {
      return ctor;
    }

    // try no-parameter constructor
    ctor = ConstructorMatch.findBestConstructor(cls);
    return ctor;
  }

  private <T extends OpMode> T constructOpModeClass(Class<T> cls) {
    Optional<ConstructorMatch<T>> constructor = findOpModeConstructor(cls);
    if (constructor.isEmpty()) {
      DriverStationErrors.reportError(
          "No suitable constructor to instantiate OpMode " + cls.getSimpleName(), true);
      return null;
    }
    try {
      return constructor.get().newInstance(this);
    } catch (ReflectiveOperationException e) {
      throw new RuntimeException(
          "Could not instantiate OpMode " + cls.getSimpleName(), e.getCause());
    }
  }

  private void checkOpModeClass(Class<?> cls) {
    // the class must be a subclass of OpMode
    if (!OpMode.class.isAssignableFrom(cls)) {
      throw new IllegalArgumentException("not a subclass of OpMode");
    }
    int modifiers = cls.getModifiers();
    // it cannot be abstract
    if (Modifier.isAbstract(modifiers)) {
      throw new IllegalArgumentException("is abstract");
    }
    // it must be public
    if (!Modifier.isPublic(modifiers)) {
      throw new IllegalArgumentException("not public");
    }
    // it must not be a non-static inner class
    if (cls.getEnclosingClass() != null && !Modifier.isStatic(modifiers)) {
      throw new IllegalArgumentException("is a non-static inner class");
    }
    // it must have a public no-arg constructor or a public constructor that accepts this class
    // (or a superclass/interface) as an argument
    if (findOpModeConstructor(cls).isEmpty()) {
      throw new IllegalArgumentException(
          "missing public no-arg constructor or constructor accepting "
              + getClass().getSimpleName());
    }
  }

  /**
   * Adds an opmode using a factory function that creates the opmode. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param textColor text color, or null for default
   * @param backgroundColor background color, or null for default
   * @param factory factory function to create the opmode
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(
      RobotMode mode,
      String name,
      String group,
      String description,
      Color textColor,
      Color backgroundColor,
      Supplier<OpMode> factory) {
    long id = RobotState.addOpMode(mode, name, group, description, textColor, backgroundColor);
    m_opModes.put(id, new OpModeFactory(name, factory));
  }

  /**
   * Adds an opmode using a factory function that creates the opmode. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param factory factory function to create the opmode
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(
      RobotMode mode, String name, String group, String description, Supplier<OpMode> factory) {
    addOpMode(mode, name, group, description, null, null, factory);
  }

  /**
   * Adds an opmode using a factory function that creates the opmode. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param factory factory function to create the opmode
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(RobotMode mode, String name, String group, Supplier<OpMode> factory) {
    addOpMode(mode, name, group, "", factory);
  }

  /**
   * Adds an opmode using a factory function that creates the opmode. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param factory factory function to create the opmode
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(RobotMode mode, String name, Supplier<OpMode> factory) {
    addOpMode(mode, name, "", factory);
  }

  /**
   * Adds an opmode for an opmode class. The class must be a public, non-abstract subclass of OpMode
   * with a public constructor that either takes no arguments or accepts a single argument
   * assignable from this robot class type (the latter is preferred; if multiple match, the most
   * specific parameter type is used). It's necessary to call publishOpModes() to make the added
   * mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param textColor text color, or null for default
   * @param backgroundColor background color, or null for default
   * @param cls class to add
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(
      RobotMode mode,
      String name,
      String group,
      String description,
      Color textColor,
      Color backgroundColor,
      Class<? extends OpMode> cls) {
    checkOpModeClass(cls);
    addOpMode(
        mode,
        name,
        group,
        description,
        textColor,
        backgroundColor,
        () -> constructOpModeClass(cls));
  }

  /**
   * Adds an opmode for an opmode class. The class must be a public, non-abstract subclass of OpMode
   * with a public constructor that either takes no arguments or accepts a single argument
   * assignable from this robot class type (the latter is preferred; if multiple match, the most
   * specific parameter type is used). It's necessary to call publishOpModes() to make the added
   * mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param cls class to add
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(
      RobotMode mode, String name, String group, String description, Class<? extends OpMode> cls) {
    addOpMode(mode, name, group, description, null, null, cls);
  }

  /**
   * Adds an opmode for an opmode class. The class must be a public, non-abstract subclass of OpMode
   * with a public constructor that either takes no arguments or accepts a single argument
   * assignable from this robot class type (the latter is preferred; if multiple match, the most
   * specific parameter type is used). It's necessary to call publishOpModes() to make the added
   * mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param cls class to add
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(RobotMode mode, String name, String group, Class<? extends OpMode> cls) {
    addOpMode(mode, name, group, "", cls);
  }

  /**
   * Adds an opmode for an opmode class. The class must be a public, non-abstract subclass of OpMode
   * with a public constructor that either takes no arguments or accepts a single argument
   * assignable from this robot class type (the latter is preferred; if multiple match, the most
   * specific parameter type is used). It's necessary to call publishOpModes() to make the added
   * mode visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param cls class to add
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addOpMode(RobotMode mode, String name, Class<? extends OpMode> cls) {
    addOpMode(mode, name, "", cls);
  }

  private void addOpModeClassImpl(
      Class<? extends OpMode> cls,
      RobotMode mode,
      String name,
      String group,
      String description,
      String textColor,
      String backgroundColor) {
    if (name == null || name.isBlank()) {
      name = cls.getSimpleName();
    }
    Color tColor = textColor.isBlank() ? null : Color.fromString(textColor);
    Color bColor = backgroundColor.isBlank() ? null : Color.fromString(backgroundColor);
    long id = RobotState.addOpMode(mode, name, group, description, tColor, bColor);
    m_opModes.put(id, new OpModeFactory(name, () -> constructOpModeClass(cls)));
  }

  private void addAnnotatedOpModeImpl(
      Class<? extends OpMode> cls, Autonomous auto, Teleop teleop, Utility utility) {
    checkOpModeClass(cls);

    // add an opmode for each annotation
    if (auto != null) {
      addOpModeClassImpl(
          cls,
          RobotMode.AUTONOMOUS,
          auto.name(),
          auto.group(),
          auto.description(),
          auto.textColor(),
          auto.backgroundColor());
    }
    if (teleop != null) {
      addOpModeClassImpl(
          cls,
          RobotMode.TELEOPERATED,
          teleop.name(),
          teleop.group(),
          teleop.description(),
          teleop.textColor(),
          teleop.backgroundColor());
    }
    if (utility != null) {
      addOpModeClassImpl(
          cls,
          RobotMode.UTILITY,
          utility.name(),
          utility.group(),
          utility.description(),
          utility.textColor(),
          utility.backgroundColor());
    }
  }

  /**
   * Adds an opmode for an opmode class annotated with {@link Autonomous}, {@link Teleop}, or {@link
   * Utility}. The class must be a public, non-abstract subclass of OpMode with a public constructor
   * that either takes no arguments or accepts a single argument assignable from this robot class
   * type (if multiple match, the most specific parameter type is used). It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * @param cls class to add
   * @throws IllegalArgumentException if class does not meet criteria
   */
  public void addAnnotatedOpMode(Class<? extends OpMode> cls) {
    Autonomous auto = cls.getAnnotation(Autonomous.class);
    Teleop teleop = cls.getAnnotation(Teleop.class);
    Utility utility = cls.getAnnotation(Utility.class);
    if (auto == null && teleop == null && utility == null) {
      throw new IllegalArgumentException("must be annotated with Autonomous, Teleop, or Utility");
    }
    addAnnotatedOpModeImpl(cls, auto, teleop, utility);
  }

  private void addAnnotatedOpModeClass(String name) {
    // trim ".class" from end
    String className = name.replace('/', '.').substring(0, name.length() - 6);
    Class<? extends OpMode> cls;
    try {
      cls =
          Class.forName(className, false, Thread.currentThread().getContextClassLoader())
              .asSubclass(OpMode.class);
    } catch (ClassNotFoundException | ClassCastException e) {
      return;
    }
    Autonomous auto = cls.getAnnotation(Autonomous.class);
    Teleop teleop = cls.getAnnotation(Teleop.class);
    Utility utility = cls.getAnnotation(Utility.class);
    if (auto == null && teleop == null && utility == null) {
      return;
    }
    try {
      addAnnotatedOpModeImpl(cls, auto, teleop, utility);
    } catch (IllegalArgumentException e) {
      reportAddOpModeError(cls, e.getMessage());
    }
  }

  private void addAnnotatedOpModeClassesDir(File root, File dir, String packagePath) {
    File[] files = dir.listFiles();
    if (files == null) {
      return;
    }
    for (File file : files) {
      if (file.isDirectory()) {
        addAnnotatedOpModeClassesDir(root, file, packagePath);
      } else if (file.getName().endsWith(".class")) {
        String relPath = root.toPath().relativize(file.toPath()).toString().replace('\\', '/');
        addAnnotatedOpModeClass(packagePath + "." + relPath);
      }
    }
  }

  /**
   * Scans for classes in the specified package and all nested packages that are annotated with
   * {@link Autonomous}, {@link Teleop}, or {@link Utility} and registers them. It's necessary to
   * call publishOpModes() to make the added modes visible to the driver station.
   *
   * @param pkg package to scan
   */
  public void addAnnotatedOpModeClasses(Package pkg) {
    String packageName = pkg.getName();
    String packagePath = packageName.replace('.', '/');
    ClassLoader classLoader = Thread.currentThread().getContextClassLoader();

    try {
      Enumeration<URL> resources = classLoader.getResources(packagePath);
      while (resources.hasMoreElements()) {
        URL resource = resources.nextElement();
        if ("jar".equals(resource.getProtocol())) {
          var connection = resource.openConnection();
          if (!(connection instanceof JarURLConnection jarConnection)) {
            DriverStationErrors.reportError(
                "Error scanning OpModes from "
                    + resource
                    + ": expected JarURLConnection, got "
                    + connection.getClass().getSimpleName(),
                false);
            continue;
          }
          jarConnection.setUseCaches(false);
          try (JarFile jar = jarConnection.getJarFile()) {
            Enumeration<JarEntry> entries = jar.entries();
            while (entries.hasMoreElements()) {
              String name = entries.nextElement().getName();
              if (!name.startsWith(packagePath) || !name.endsWith(".class")) {
                continue;
              }
              addAnnotatedOpModeClass(name);
            }
          }
        } else if ("file".equals(resource.getProtocol())) {
          // Handle .class files in directories
          File dir = new File(resource.toURI());
          if (dir.exists() && dir.isDirectory()) {
            addAnnotatedOpModeClassesDir(dir, dir, packagePath);
          }
        }
      }
    } catch (IOException | URISyntaxException e) {
      e.printStackTrace();
    }
  }

  /**
   * Removes an operating mode option. It's necessary to call publishOpModes() to make the removed
   * mode no longer visible to the driver station.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   */
  public void removeOpMode(RobotMode mode, String name) {
    long id = RobotState.removeOpMode(mode, name);
    if (id != 0) {
      m_opModes.remove(id);
    }
  }

  /** Publishes the operating mode options to the driver station. */
  public void publishOpModes() {
    RobotState.publishOpModes();
  }

  /** Clears all operating mode options and publishes an empty list to the driver station. */
  public void clearOpModes() {
    RobotState.clearOpModes();
    m_opModes.clear();
  }

  /** Default loop period. */
  public static final double DEFAULT_PERIOD = 0.02;

  /** Constructor with default period. */
  @SuppressWarnings("this-escape")
  public OpModeRobot() {
    this(DEFAULT_PERIOD);
  }

  /**
   * Constructor with specified period.
   *
   * @param period the period at which to run the robot and opmode periodic callbacks.
   */
  @SuppressWarnings("this-escape")
  public OpModeRobot(double period) {
    m_period = period;

    // Create our own notifier and callback queue (match C++)
    m_notifier = NotifierJNI.createNotifier();
    NotifierJNI.setNotifierName(m_notifier, "OpModeRobot");

    m_startTimeNs = RobotController.getMonotonicTime();

    m_loopOverrunAlert =
        new Alert(
            "opmoderobot-loop-overrun",
            "Loop time of " + m_period + "s overrun",
            Alert.Level.MEDIUM);
    m_watchdog = new Watchdog(Seconds.of(m_period), () -> m_loopOverrunAlert.set(true));
    m_opModePeriodicOverrunAlert =
        new Alert(
            "opmode-periodic-overrun",
            "OpMode periodic() time of " + m_period + "s overrun",
            Alert.Level.MEDIUM);
    m_opModeWatchdog =
        new Watchdog(Seconds.of(m_period), () -> m_opModePeriodicOverrunAlert.set(true));

    // Add LoopFunc as periodic callback (match C++)
    addPeriodic(this::loopFunc, period);

    // Scan for annotated opmode classes within the derived class's package and subpackages
    addAnnotatedOpModeClasses(getClass().getPackage());
    RobotState.publishOpModes();

    UsageReporting.reportUsage("Framework", "OpModeRobot");
  }

  /**
   * Constructor with specified period.
   *
   * @param period the period at which to run the robot and opmode periodic callbacks.
   */
  public OpModeRobot(Time period) {
    this(period.in(Seconds));
  }

  /**
   * Constructor with specified frequency.
   *
   * @param frequency the frequency at which to run the robot and opmode periodic callbacks.
   */
  public OpModeRobot(Frequency frequency) {
    this(frequency.asPeriod());
  }

  /**
   * Add a callback to run at a specific period.
   *
   * <p>This callback will be registered with the framework immediately when this method is called
   * and will begin executing as soon as it is registered.
   *
   * @param callback The callback to run.
   * @param period The period at which to run the callback in seconds.
   */
  public final void addPeriodic(Runnable callback, double period) {
    addPeriodic(callback, period, 0);
  }

  /**
   * Add a callback to run at a specific period with a starting time offset.
   *
   * <p>This callback will be registered with the framework immediately when this method is called
   * and will begin executing as soon as it is registered.
   *
   * @param callback The callback to run.
   * @param period The period at which to run the callback in seconds.
   * @param offset The offset from the common starting time in seconds. This is useful for
   *     scheduling a callback in a different timeslot relative to OpModeRobot.
   */
  public final void addPeriodic(Runnable callback, double period, double offset) {
    m_callbacks.add(callback, m_startTimeNs, period, offset);
  }

  /**
   * Registers a handler that runs after an opmode has been selected on the Driver Station and
   * constructed, before it is started. This runs once per selection, whether or not the robot is
   * enabled.
   *
   * <p>Handlers run in registration order.
   *
   * @param handler The handler to register.
   * @return An ID that can be passed to {@link #removeListener(int)}.
   */
  public int addOpModeSelectListener(OpModeEventHandler handler) {
    return addOpModeSelectListener(handler, false);
  }

  /**
   * Registers a handler that runs after an opmode has been selected on the Driver Station and
   * constructed, before it is started. This runs once per selection, whether or not the robot is
   * enabled.
   *
   * <p>Handlers run in registration order.
   *
   * @param handler The handler to register.
   * @param notifyImmediately If true and an opmode is already selected, the handler is also called
   *     synchronously during registration for that opmode. This lets a handler registered after
   *     selection (for example, from a periodic method) still observe the current opmode.
   * @return An ID that can be passed to {@link #removeListener(int)}.
   */
  public int addOpModeSelectListener(OpModeEventHandler handler, boolean notifyImmediately) {
    int id = addListener(m_selectListeners, handler);
    if (notifyImmediately && m_currentOpMode != null && m_selectListenersNotified) {
      try {
        handler.accept(m_currentOpModeName, m_currentOpMode);
      } catch (Throwable t) {
        m_selectListeners.remove(id);
        throw t;
      }
    }
    return id;
  }

  /**
   * Registers a handler that runs after the opmode's {@link OpMode#start()} has run, when the robot
   * is enabled with the opmode selected.
   *
   * <p>Handlers run in registration order.
   *
   * @param handler The handler to register.
   * @return An ID that can be passed to {@link #removeListener(int)}.
   */
  public int addOpModeStartListener(OpModeEventHandler handler) {
    return addOpModeStartListener(handler, false);
  }

  /**
   * Registers a handler that runs after the opmode's {@link OpMode#start()} has run, when the robot
   * is enabled with the opmode selected.
   *
   * <p>Handlers run in registration order.
   *
   * @param handler The handler to register.
   * @param notifyImmediately If true and the current opmode has already been started, the handler
   *     is also called synchronously during registration for that opmode.
   * @return An ID that can be passed to {@link #removeListener(int)}.
   */
  public int addOpModeStartListener(OpModeEventHandler handler, boolean notifyImmediately) {
    int id = addListener(m_startListeners, handler);
    if (notifyImmediately && m_currentOpMode != null && m_startListenersNotified) {
      try {
        handler.accept(m_currentOpModeName, m_currentOpMode);
      } catch (Throwable t) {
        m_startListeners.remove(id);
        throw t;
      }
    }
    return id;
  }

  /**
   * Registers a handler that runs before the opmode's {@link OpMode#end()} runs. This is only
   * called for opmodes that were started.
   *
   * <p>Handlers run in reverse registration order.
   *
   * @param handler The handler to register.
   * @return An ID that can be passed to {@link #removeListener(int)}.
   */
  public int addOpModeStopListener(OpModeEventHandler handler) {
    return addListener(m_stopListeners, handler);
  }

  /**
   * Registers a handler that runs before the opmode's {@link OpMode#close()} runs. This is called
   * for every opmode that was constructed, including ones that were selected but never started.
   *
   * <p>Handlers run in reverse registration order.
   *
   * @param handler The handler to register.
   * @return An ID that can be passed to {@link #removeListener(int)}.
   */
  public int addOpModeCloseListener(OpModeEventHandler handler) {
    return addListener(m_closeListeners, handler);
  }

  /**
   * Removes a handler registered with one of the add*Listener methods. Does nothing if the ID is
   * not registered.
   *
   * @param id The ID returned when the handler was registered.
   */
  public void removeListener(int id) {
    m_selectListeners.remove(id);
    m_startListeners.remove(id);
    m_stopListeners.remove(id);
    m_closeListeners.remove(id);
  }

  private int addListener(Map<Integer, OpModeEventHandler> listeners, OpModeEventHandler handler) {
    int id = m_nextListenerId++;
    listeners.put(id, handler);
    return id;
  }

  /**
   * Get the period at which robot and opmode periodic callbacks are run.
   *
   * @return The period at which robot and opmode periodic callbacks are run.
   */
  public double getPeriod() {
    return m_period;
  }

  /**
   * Code that needs to know the DS state should go here.
   *
   * <p>Users should override this method for initialization that needs to occur after the DS is
   * connected, such as needing the alliance information.
   */
  public void driverStationConnected() {}

  /**
   * Function called periodically every loop, regardless of enabled state or OpMode selection.
   *
   * <p>Runs after {@link #disabledPeriodic()}, the opmode's {@code disabledPeriodic()}, {@link
   * #enabledPeriodic()}, and {@link #nonePeriodic()}, and before {@link #simulationPeriodic()}.
   * When an opmode is enabled, this runs after its {@code periodic()} in the same loop.
   */
  public void robotPeriodic() {}

  /** Function called once during robot initialization in simulation. */
  public void simulationStart() {}

  /**
   * Function called periodically in simulation.
   *
   * <p>Runs after {@link #robotPeriodic()} and the enabled opmode's {@code periodic()} in the same
   * loop.
   */
  public void simulationPeriodic() {}

  /** Function called each time disabled mode starts. */
  public void disabledStart() {}

  /**
   * Function called periodically while the robot is disabled.
   *
   * <p>Runs first in the loop, before the selected opmode's {@code disabledPeriodic()}, {@link
   * #nonePeriodic()}, and {@link #robotPeriodic()}. Never runs while enabled.
   */
  public void disabledPeriodic() {}

  /** Function called each time disabled mode ends. */
  public void disabledEnd() {}

  /**
   * Function called periodically anytime when no opmode is selected, including when the Driver
   * Station is disconnected.
   *
   * <p>Runs after {@link #disabledPeriodic()} and before {@link #robotPeriodic()}.
   */
  public void nonePeriodic() {}

  /**
   * Function called periodically while the robot is enabled and there is a current opmode.
   *
   * <p>Runs before {@link #robotPeriodic()}. When an opmode is enabled, this runs before its {@code
   * periodic()} in the same period. Never runs while disabled or when no opmode is selected.
   */
  public void enabledPeriodic() {}

  /**
   * Return the system clock time in nanoseconds for the start of the current periodic loop. This is
   * in the same time base as Timer.getMonotonicTimestamp(), but is stable through a loop. It is
   * updated at the beginning of every periodic callback (including the normal periodic loop).
   *
   * @return Robot running time in nanoseconds, as of the start of the current periodic function.
   */
  public long getLoopStartTime() {
    return m_callbacks.getLoopStartTime();
  }

  /** Main robot loop function. Handles disabled mode logic and opmode management. */
  private void loopFunc() {
    DriverStationBackend.refreshData();

    // Get current enabled state and opmode
    DriverStationBackend.refreshControlWordFromCache(m_word);
    m_watchdog.reset();
    final boolean enabled = m_word.isEnabled();
    // Treat disabled as unknown
    final RobotMode mode = enabled ? m_word.getRobotMode() : RobotMode.UNKNOWN;
    long modeId = m_word.isDSAttached() ? m_word.getOpModeId() : 0;

    boolean modeChanged = modeId != m_lastModeId;
    m_lastModeId = modeId;

    if (!m_calledDriverStationConnected && m_word.isDSAttached()) {
      m_calledDriverStationConnected = true;
      driverStationConnected();
    }

    // Handle opmode changes: tear down the old opmode if the selection changed
    if (modeChanged && m_currentOpMode != null) {
      endCurrentOpMode();
    }

    // Set up new opmode
    if (modeId != 0 && m_currentOpMode == null && modeChanged) {
      OpModeFactory factory = m_opModes.get(modeId);
      if (factory != null) {
        m_currentOpModeName = factory.name();
        System.out.println("********** Creating OpMode " + m_currentOpModeName + " **********");
        m_currentOpMode = factory.supplier().get();
        if (m_currentOpMode != null) {
          // Register the opmode's additional periodic callbacks immediately on creation
          m_activeOpModeCallbacks.addAll(m_currentOpMode.getCallbacks());
          m_callbacks.addAll(m_activeOpModeCallbacks);

          // extra DisabledPeriodic call
          if (enabled) {
            m_currentOpMode.disabledPeriodic();
            m_watchdog.addEpoch("OpMode::DisabledPeriodic()");
          }
          m_selectListenersNotified = true;
          List.copyOf(m_selectListeners.values())
              .forEach(handler -> handler.accept(m_currentOpModeName, m_currentOpMode));
        }
      } else {
        DriverStationErrors.reportError("No OpMode found for mode " + modeId, false);
      }
    }

    // If mode changed, call disabled end and start functions
    if (m_lastMode != mode) {
      if (m_lastMode == RobotMode.UNKNOWN) {
        // Transitioning out of disabled
        disabledEnd();
      }
      if (mode == RobotMode.UNKNOWN) {
        // Transitioning to disabled. Only tear down an opmode that was actually
        // running; a freshly selected opmode entering its disabled phase must
        // persist so it can be started on the next enable.
        if (m_currentOpMode != null && m_currentOpModeStarted) {
          endCurrentOpMode();
          m_lastModeId = -1; // force recreate next loop
        }
        disabledStart();
        m_watchdog.addEpoch("disabledStart()");
      }
      m_lastMode = mode;
    }

    // Start the opmode if enabled and not already started. This single check
    // covers both the disabled->enabled transition and an opmode constructed
    // while the robot is already enabled.
    if (enabled && m_currentOpMode != null && !m_currentOpModeStarted) {
      startCurrentOpMode();
    }

    // Call periodic functions based on current state
    DriverStationJNI.observeUserProgram(m_word.getNative());
    if (!enabled) {
      disabledPeriodic();
      m_watchdog.addEpoch("disabledPeriodic()");

      // Call opmode disabledPeriodic if we have one
      if (m_currentOpMode != null) {
        m_currentOpMode.disabledPeriodic();
        m_watchdog.addEpoch("opMode.disabledPeriodic()");
      }
    } else if (m_currentOpMode != null) {
      // Call enabledPeriodic when enabled with a current opmode
      enabledPeriodic();
      m_watchdog.addEpoch("enabledPeriodic()");
      runOpModePeriodic(m_currentOpMode);
      m_watchdog.addEpoch("opMode.periodic()");
    }

    // Call nonePeriodic when no opmode is selected
    if (modeId == 0) {
      nonePeriodic();
      m_watchdog.addEpoch("nonePeriodic()");
    }

    // Always call robotPeriodic
    robotPeriodic();
    m_watchdog.addEpoch("robotPeriodic()");

    TunableRegistry.update();
    m_watchdog.addEpoch("TunableRegistry.update()");

    // Call simulationPeriodic if in simulation
    if (isSimulation()) {
      HAL.simPeriodicBefore();
      simulationPeriodic();
      HAL.simPeriodicAfter();
      m_watchdog.addEpoch("simulationPeriodic()");
    }

    m_watchdog.disable();

    // Flush NetworkTables
    NetworkTableInstance.getDefault().flushLocal();

    // Warn on loop time overruns, and clear the alert once the loop is back on time
    if (m_watchdog.isExpired()) {
      m_watchdog.printEpochs();
    }
    m_loopOverrunAlert.set(m_watchdog.isExpired());
  }

  private void startCurrentOpMode() {
    if (m_currentOpMode == null || m_currentOpModeStarted) {
      return;
    }

    System.out.println("********** Starting OpMode " + m_currentOpModeName + " **********");

    m_currentOpModeStarted = true;

    m_currentOpMode.start();
    m_watchdog.addEpoch("opMode.start()");

    m_startListenersNotified = true;
    List.copyOf(m_startListeners.values())
        .forEach(handler -> handler.accept(m_currentOpModeName, m_currentOpMode));
  }

  private void runOpModePeriodic(OpMode opMode) {
    m_opModeWatchdog.reset();
    opMode.periodic();
    m_opModeWatchdog.disable();

    // Alert on opmode periodic() overruns, and clear the alert once it's back on time
    m_opModePeriodicOverrunAlert.set(m_opModeWatchdog.isExpired());
  }

  private void endCurrentOpMode() {
    // If the opmode was started, end it.
    if (m_currentOpModeStarted) {
      System.out.println("********** Ending OpMode " + m_currentOpModeName + " **********");

      List.copyOf(m_stopListeners.sequencedValues().reversed())
          .forEach(handler -> handler.accept(m_currentOpModeName, m_currentOpMode));

      m_currentOpMode.end();
      m_watchdog.addEpoch("opMode.end()");

      m_currentOpModeStarted = false;
      m_startListenersNotified = false;
      m_opModePeriodicOverrunAlert.set(false);
    }

    // The additional getCallbacks() callbacks are registered immediately on construction (even
    // while disabled), so always remove them regardless of whether the opmode was started.
    m_callbacks.removeAll(m_activeOpModeCallbacks);
    m_activeOpModeCallbacks.clear();

    List.copyOf(m_closeListeners.sequencedValues().reversed())
        .forEach(handler -> handler.accept(m_currentOpModeName, m_currentOpMode));

    // regardless of whether opmode was started, close it and set to null
    System.out.println("********** Closing OpMode " + m_currentOpModeName + " **********");
    m_currentOpMode.close();
    m_selectListenersNotified = false;
    m_currentOpMode = null;
    m_currentOpModeName = null;
  }

  /** Provide an alternate "main loop" via startCompetition(). */
  @Override
  public final void startCompetition() {
    if (isSimulation()) {
      simulationStart();
    }

    // Tell the DS that the robot is ready to be enabled
    System.out.println("********** Robot program startup complete **********");
    RobotState.observeUserProgramStarting();

    // Loop forever, calling the callback system which handles periodic functions
    while (true) {
      if (!m_callbacks.runCallbacks(m_notifier)) {
        break;
      }
    }
  }

  @Override
  public void close() {
    m_loopOverrunAlert.close();
    m_opModePeriodicOverrunAlert.close();
    NotifierJNI.destroyNotifier(m_notifier);
    super.close();
  }

  /** Ends the main loop in startCompetition(). */
  @Override
  public final void endCompetition() {
    NotifierJNI.destroyNotifier(m_notifier);
  }

  /** Prints list of epochs added so far and their times. */
  public void printWatchdogEpochs() {
    m_watchdog.printEpochs();
  }
}
