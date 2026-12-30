// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.system;

import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.TimeUnit;
import java.util.function.Consumer;
import org.wpilib.driverstation.DriverStationErrors;

/**
 * A class for keeping track of how much time it takes for different parts of code to execute. This
 * is done with epochs, that are added by calls to {@link #addEpoch(String)}, and can be printed
 * with a call to {@link #printEpochs()}.
 *
 * <p>Epochs are a way to partition the time elapsed so that when overruns occur, one can determine
 * which parts of an operation consumed the most time.
 */
public class Tracer {
  private static final long MIN_PRINT_PERIOD = 1_000_000_000; // nanoseconds

  // Do not let a slow Driver Station build up an unbounded backlog or run work on the caller.
  static final int MAX_PENDING_REPORTS = 16;
  private static final ThreadPoolExecutor m_epochReporter =
      new ThreadPoolExecutor(
          1,
          1,
          0L,
          TimeUnit.SECONDS,
          new ArrayBlockingQueue<>(MAX_PENDING_REPORTS),
          Thread.ofPlatform().daemon().name("EpochReporter").factory(),
          new ThreadPoolExecutor.DiscardPolicy());

  static {
    // Avoid starting a thread in a loop that has already overrun.
    m_epochReporter.prestartCoreThread();
  }

  private final Consumer<String> m_reporter;
  private long m_lastEpochsPrintTime; // nanoseconds
  private long m_startTime; // nanoseconds

  private final Map<String, Long> m_epochs = new HashMap<>(); // nanoseconds

  /** Tracer constructor. */
  public Tracer() {
    this(Tracer::reportEpochsToDriverStation);
  }

  Tracer(Consumer<String> reporter) {
    m_reporter = reporter;
    resetTimer();
  }

  /** Clears all epochs. */
  public void clearEpochs() {
    m_epochs.clear();
    resetTimer();
  }

  /** Restarts the epoch timer. */
  public final void resetTimer() {
    m_startTime = RobotController.getMonotonicTime();
  }

  /**
   * Adds time since last epoch to the list printed by printEpochs().
   *
   * <p>Epochs are a way to partition the time elapsed so that when overruns occur, one can
   * determine which parts of an operation consumed the most time.
   *
   * <p>This should be called immediately after execution has finished, with a call to this method
   * or {@link #resetTimer()} before execution.
   *
   * @param epochName The name to associate with the epoch.
   */
  public void addEpoch(String epochName) {
    long currentTime = RobotController.getMonotonicTime();
    m_epochs.put(epochName, currentTime - m_startTime);
    m_startTime = currentTime;
  }

  /**
   * Queues the current epochs for formatting and reporting to the Driver Station on a background
   * thread. If the shared queue is full, the new report is dropped.
   */
  public void printEpochs() {
    if (shouldPrint()) {
      // The next loop can clear or reuse the tracer before reporting finishes. Preserve the
      // current iteration order and never read the live map on the reporting thread.
      var epochs = new LinkedHashMap<>(m_epochs);
      m_epochReporter.execute(() -> reportEpochs(epochs));
    }
  }

  /**
   * Formats the current epochs and calls the supplied consumer on the calling thread.
   *
   * <p>This overload can be useful for logging to a file, etc.
   *
   * @param output the stream that the output is sent to
   */
  public void printEpochs(Consumer<String> output) {
    if (shouldPrint()) {
      output.accept(formatEpochs(m_epochs));
    }
  }

  private static void reportEpochsToDriverStation(String message) {
    DriverStationErrors.reportWarning(message, false);
  }

  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  private void reportEpochs(Map<String, Long> epochs) {
    try {
      m_reporter.accept(formatEpochs(epochs));
    } catch (Throwable ignored) {
      // A failed report must not stop the shared reporting thread.
    }
  }

  private boolean shouldPrint() {
    long now = RobotController.getMonotonicTime();
    if (now - m_lastEpochsPrintTime <= MIN_PRINT_PERIOD) {
      return false;
    }
    m_lastEpochsPrintTime = now;
    return !m_epochs.isEmpty();
  }

  private static String formatEpochs(Map<String, Long> epochs) {
    StringBuilder sb = new StringBuilder();
    epochs.forEach((key, value) -> sb.append(String.format("\t%s: %.6fs\n", key, value / 1.0e9)));
    return sb.toString();
  }
}
