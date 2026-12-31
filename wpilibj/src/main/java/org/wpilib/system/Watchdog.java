// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.system;

import static org.wpilib.units.Units.Seconds;

import java.io.Closeable;
import java.util.PriorityQueue;
import java.util.concurrent.locks.ReentrantLock;
import org.wpilib.driverstation.DriverStationErrors;
import org.wpilib.hardware.hal.HALUtil;
import org.wpilib.hardware.hal.NotifierJNI;
import org.wpilib.units.measure.Time;
import org.wpilib.util.WPIUtilJNI;

/**
 * A class that's a wrapper around a watchdog timer.
 *
 * <p>When the timer expires, the user-provided callback runs before the timeout warning is reported
 * to the Driver Station.
 *
 * <p>The watchdog is initialized disabled, so the user needs to call enable() before use.
 *
 * <p>Callback failures are reported to the Driver Station so other watchdogs can keep running.
 * Interrupt status set by callbacks is cleared before dispatching other watchdogs.
 */
public class Watchdog implements Closeable, Comparable<Watchdog> {
  // Used for timeout print rate-limiting
  private static final long MIN_PRINT_PERIOD = 1_000_000_000L; // ns

  // Monotonic times in nanoseconds. Seconds in a double can't hold
  // nanosecond-resolution timestamps once the clock is large.
  private long m_startTime;
  private double m_timeout;
  private long m_expirationTime;
  private Runnable m_callback;
  private final Object m_callbackMutex = new Object();
  private long m_lastTimeoutPrint; // ns

  boolean m_isExpired;

  private volatile boolean m_suppressTimeoutMessage;

  private final Tracer m_tracer;

  private static final PriorityQueue<Watchdog> m_watchdogs = new PriorityQueue<>();
  private static ReentrantLock m_queueMutex = new ReentrantLock();
  private static int m_notifier;

  static {
    m_notifier = NotifierJNI.createNotifier();
    NotifierJNI.setNotifierName(m_notifier, "Watchdog");
    startDaemonThread(Watchdog::schedulerFunc);
  }

  /**
   * Watchdog constructor.
   *
   * @param timeout The watchdog's timeout in seconds with nanosecond resolution.
   * @param callback This function is called when the timeout expires.
   */
  public Watchdog(double timeout, Runnable callback) {
    m_timeout = timeout;
    m_callback = callback;
    m_tracer = new Tracer();
  }

  /**
   * Watchdog constructor.
   *
   * @param timeout The watchdog's timeout with nanosecond resolution.
   * @param callback This function is called when the timeout expires.
   */
  public Watchdog(Time timeout, Runnable callback) {
    this(timeout.in(Seconds), callback);
  }

  /**
   * Disables the watchdog and prevents any further callbacks. If the callback is running, this
   * waits for it to finish, so resources the callback uses can be safely closed afterward.
   */
  @Override
  public void close() {
    synchronized (m_callbackMutex) {
      m_callback = () -> {};
    }
    disable();
  }

  @Override
  public boolean equals(Object obj) {
    return obj instanceof Watchdog watchdog && m_expirationTime == watchdog.m_expirationTime;
  }

  @Override
  public int hashCode() {
    return Long.hashCode(m_expirationTime);
  }

  @Override
  public int compareTo(Watchdog rhs) {
    // Elements with sooner expiration times are sorted as lesser. The head of
    // Java's PriorityQueue is the least element.
    return Long.compare(m_expirationTime, rhs.m_expirationTime);
  }

  /**
   * Returns the time in seconds since the watchdog was last fed.
   *
   * @return The time in seconds since the watchdog was last fed.
   */
  public double getTime() {
    return (HALUtil.getMonotonicTime() - m_startTime) / 1e9;
  }

  /**
   * Sets the watchdog's timeout.
   *
   * @param timeout The watchdog's timeout in seconds with nanosecond resolution.
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals") // Equal deadlines do not imply identity.
  public void setTimeout(double timeout) {
    m_startTime = HALUtil.getMonotonicTime();
    m_tracer.clearEpochs();

    m_queueMutex.lock();
    try {
      m_timeout = timeout;
      m_isExpired = false;

      m_watchdogs.removeIf(watchdog -> watchdog == this);
      m_expirationTime = m_startTime + Math.round(m_timeout * 1e9);
      m_watchdogs.add(this);
      updateAlarm(false);
    } finally {
      m_queueMutex.unlock();
    }
  }

  /**
   * Returns the watchdog's timeout in seconds.
   *
   * @return The watchdog's timeout in seconds.
   */
  public double getTimeout() {
    m_queueMutex.lock();
    try {
      return m_timeout;
    } finally {
      m_queueMutex.unlock();
    }
  }

  /**
   * Returns true if the watchdog timer has expired.
   *
   * @return True if the watchdog timer has expired.
   */
  public boolean isExpired() {
    m_queueMutex.lock();
    try {
      return m_isExpired;
    } finally {
      m_queueMutex.unlock();
    }
  }

  /**
   * Adds time since last epoch to the list printed by printEpochs().
   *
   * @see Tracer#addEpoch(String)
   * @param epochName The name to associate with the epoch.
   */
  public void addEpoch(String epochName) {
    m_tracer.addEpoch(epochName);
  }

  /**
   * Queues the current epochs for background reporting to the Driver Station.
   *
   * @see Tracer#printEpochs()
   */
  public void printEpochs() {
    m_tracer.printEpochs();
  }

  /**
   * Resets the watchdog timer.
   *
   * <p>This also enables the timer if it was previously disabled.
   */
  public void reset() {
    enable();
  }

  /** Enables the watchdog timer. */
  @SuppressWarnings("PMD.CompareObjectsWithEquals") // Equal deadlines do not imply identity.
  public void enable() {
    m_startTime = HALUtil.getMonotonicTime();
    m_tracer.clearEpochs();

    m_queueMutex.lock();
    try {
      m_isExpired = false;

      m_watchdogs.removeIf(watchdog -> watchdog == this);
      m_expirationTime = m_startTime + Math.round(m_timeout * 1e9);
      m_watchdogs.add(this);
      updateAlarm(false);
    } finally {
      m_queueMutex.unlock();
    }
  }

  /** Disables the watchdog timer. */
  @SuppressWarnings("PMD.CompareObjectsWithEquals") // Equal deadlines do not imply identity.
  public void disable() {
    m_queueMutex.lock();
    try {
      m_watchdogs.removeIf(watchdog -> watchdog == this);
      updateAlarm(false);
    } finally {
      m_queueMutex.unlock();
    }
  }

  /** Disables all watchdogs. For internal unit testing in WPILib. */
  public static void disableAll() {
    m_queueMutex.lock();
    try {
      m_watchdogs.clear();
      updateAlarm(false);
    } finally {
      m_queueMutex.unlock();
    }
  }

  /**
   * Enable or disable suppression of the generic timeout message.
   *
   * <p>This may be desirable if the user-provided callback already prints a more specific message.
   *
   * @param suppress Whether to suppress generic timeout message.
   */
  public void suppressTimeoutMessage(boolean suppress) {
    m_suppressTimeoutMessage = suppress;
  }

  // Package-private so tests can block the reporter without intercepting Driver Station output.
  void reportTimeout(double timeout) {
    DriverStationErrors.reportWarning(
        String.format("Watchdog not fed within %.6fs\n", timeout), false);
  }

  // Run the user's callback routine. Package-private for testing.
  void runCallback() {
    synchronized (m_callbackMutex) {
      m_callback.run();
    }
  }

  // Only the scheduler may acknowledge an alarm. A queue update can race with the
  // scheduler even before it takes the lock to dispatch the callback.
  @SuppressWarnings("resource")
  private static void updateAlarm(boolean ack) {
    if (m_watchdogs.isEmpty()) {
      NotifierJNI.cancelNotifierAlarm(m_notifier, ack);
    } else {
      NotifierJNI.setNotifierAlarm(m_notifier, m_watchdogs.peek().m_expirationTime, 0, true, ack);
    }
  }

  private static Thread startDaemonThread(Runnable target) {
    Thread inst = new Thread(target);
    inst.setDaemon(true);
    inst.start();
    return inst;
  }

  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  private static void reportCallbackFailure(Throwable failure) {
    String message;
    StackTraceElement[] stackTrace = {};
    try {
      stackTrace = failure.getStackTrace();
      message = failure.toString();
    } catch (Throwable ignored) {
      // User exceptions can override both methods. Keep any trace we already obtained.
      message = failure.getClass().getName();
    }

    try {
      DriverStationErrors.reportError(
          "Unhandled exception in Watchdog callback: " + message, stackTrace);
    } catch (Throwable ignored) {
      // A reporting failure must not stop the shared scheduler.
    }
  }

  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  private static void schedulerFunc() {
    while (!Thread.currentThread().isInterrupted()) {
      try {
        WPIUtilJNI.waitForObject(m_notifier);
      } catch (InterruptedException ex) {
        Thread.currentThread().interrupt();
        break;
      }
      long curTime = HALUtil.getMonotonicTime();

      m_queueMutex.lock();
      try {
        // The watchdog that triggered the alarm may have been removed or fed while this thread was
        // waiting for the mutex. Simulated time can also move backward, so rearm the alarm.
        if (m_watchdogs.isEmpty() || m_watchdogs.peek().m_expirationTime > curTime) {
          updateAlarm(true);
          continue;
        }

        Watchdog watchdog = m_watchdogs.poll();
        watchdog.m_isExpired = true;

        // Capture this expiration's timeout before another thread can rearm the watchdog.
        double timeout = watchdog.m_timeout;
        boolean reportTimeout = false;
        if (curTime - watchdog.m_lastTimeoutPrint > MIN_PRINT_PERIOD) {
          watchdog.m_lastTimeoutPrint = curTime;
          reportTimeout = !watchdog.m_suppressTimeoutMessage;
        }

        m_queueMutex.unlock();
        try {
          // A slow warning must not delay the callback until after the robot clears its alert.
          try {
            watchdog.runCallback();
          } catch (Throwable throwable) {
            reportCallbackFailure(throwable);
          }

          if (reportTimeout) {
            try {
              watchdog.reportTimeout(timeout);
            } catch (Throwable ignored) {
              // A reporting failure must not stop the shared scheduler.
            }
          }
        } finally {
          // User callbacks share this thread and must not interrupt the scheduler.
          Thread.interrupted();
          m_queueMutex.lock();
          updateAlarm(true);
        }
      } finally {
        m_queueMutex.unlock();
      }
    }
  }
}
