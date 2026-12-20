// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3.button;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.function.BooleanSupplier;
import java.util.function.LongSupplier;
import org.wpilib.command3.Scheduler;
import org.wpilib.command3.Trigger;
import org.wpilib.command3.internal.Commandsv3UsageReporting;
import org.wpilib.event.EventLoop;
import org.wpilib.tunable.ComplexTunable;
import org.wpilib.tunable.TunableBase;
import org.wpilib.tunable.TunableRegistry;

/**
 * Static {@link Trigger} factories for reacting to tunable changes.
 *
 * <p>Each call to {@code tuned} creates an independent observer. The trigger starts out {@code
 * false} and reports {@code true} for each poll where the backend has applied one or more tunes
 * since the last poll or trigger creation. For a {@link ComplexTunable}, this includes tunes to any
 * published descendant. Local writes do not activate the trigger.
 *
 * <p>Use {@link Trigger#ifTrue(org.wpilib.command3.Command)} to react to every poll containing a
 * tune. {@link Trigger#onTrue(org.wpilib.command3.Command)} keeps ordinary rising-edge semantics
 * and merges consecutive {@code true} polls.
 *
 * <pre>{@code
 * TunableTriggers.tuned(kP).ifTrue(applyGainsCommand);
 *
 * TunableTriggers.tuned(kP)
 *     .or(TunableTriggers.tuned(kI))
 *     .or(TunableTriggers.tuned(kD))
 *     .ifTrue(applyGainsCommand);
 *
 * Scheduler calibrationScheduler = Scheduler.createIndependentScheduler();
 * TunableTriggers.tuned(calibrationScheduler, kP).ifTrue(applyGainsCommand);
 * }</pre>
 *
 * <p>Triggers created with an explicit {@link EventLoop} are only updated when that loop is polled
 * by its owner. Commands run on the selected {@link Scheduler}, which defaults to {@link
 * Scheduler#getDefault()}.
 */
public final class TunableTriggers {
  private TunableTriggers() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /**
   * Creates a trigger for detecting backend-applied tunes to a tunable.
   *
   * <p>The trigger uses {@link Scheduler#getDefault()} for command scheduling and is polled by that
   * scheduler's {@link Scheduler#getDefaultEventLoop()}.
   *
   * @param tunable the tunable to observe; the returned trigger does not copy it
   * @return a trigger that is true for polls where this observer detected a new tuning revision
   */
  public static Trigger tuned(TunableBase tunable) {
    return tuned(Scheduler.getDefault(), tunable);
  }

  /**
   * Creates a trigger for detecting backend-applied tunes to a tunable.
   *
   * <p>The trigger uses {@link Scheduler#getDefault()} for command scheduling. The supplied event
   * loop must be polled by its owner.
   *
   * @param loop the event loop that polls this trigger
   * @param tunable the tunable to observe; the returned trigger does not copy it
   * @return a trigger that is true for polls where this observer detected a new tuning revision
   */
  public static Trigger tuned(EventLoop loop, TunableBase tunable) {
    return tuned(Scheduler.getDefault(), loop, tunable);
  }

  /**
   * Creates a trigger for detecting backend-applied tunes to a tunable.
   *
   * <p>The trigger is polled by the supplied scheduler's {@link Scheduler#getDefaultEventLoop()}.
   *
   * @param scheduler the scheduler that should execute triggered commands
   * @param tunable the tunable to observe; the returned trigger does not copy it
   * @return a trigger that is true for polls where this observer detected a new tuning revision
   */
  public static Trigger tuned(Scheduler scheduler, TunableBase tunable) {
    requireNonNullParam(scheduler, "scheduler", "tuned");
    return tuned(scheduler, scheduler.getDefaultEventLoop(), tunable);
  }

  /**
   * Creates a trigger for detecting backend-applied tunes to a tunable.
   *
   * <p>The supplied event loop must be polled by its owner.
   *
   * @param scheduler the scheduler that should execute triggered commands
   * @param loop the event loop that polls this trigger
   * @param tunable the tunable to observe; the returned trigger does not copy it
   * @return a trigger that is true for polls where this observer detected a new tuning revision
   */
  public static Trigger tuned(Scheduler scheduler, EventLoop loop, TunableBase tunable) {
    requireNonNullParam(tunable, "tunable", "tuned");
    Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.TUNABLE_TRIGGERS_TUNED);
    return observe(scheduler, loop, () -> TunableRegistry.getTuneRevision(tunable));
  }

  /**
   * Creates a trigger for backend-applied tunes to any published descendant of a complex tunable.
   *
   * @param tunable the complex tunable to observe
   * @return a trigger using {@link Scheduler#getDefault()} and its default event loop
   */
  public static Trigger tuned(ComplexTunable tunable) {
    return tuned(Scheduler.getDefault(), tunable);
  }

  /**
   * Creates a trigger for backend-applied tunes to any published descendant of a complex tunable.
   *
   * @param loop the event loop that polls this trigger
   * @param tunable the complex tunable to observe
   * @return a trigger using {@link Scheduler#getDefault()} and the supplied event loop
   */
  public static Trigger tuned(EventLoop loop, ComplexTunable tunable) {
    return tuned(Scheduler.getDefault(), loop, tunable);
  }

  /**
   * Creates a trigger for backend-applied tunes to any published descendant of a complex tunable.
   *
   * @param scheduler the scheduler that should execute triggered commands
   * @param tunable the complex tunable to observe
   * @return a trigger polled by the supplied scheduler's {@link Scheduler#getDefaultEventLoop()}
   */
  public static Trigger tuned(Scheduler scheduler, ComplexTunable tunable) {
    requireNonNullParam(scheduler, "scheduler", "tuned");
    return tuned(scheduler, scheduler.getDefaultEventLoop(), tunable);
  }

  /**
   * Creates a trigger for backend-applied tunes to any published descendant of a complex tunable.
   *
   * @param scheduler the scheduler that should execute triggered commands
   * @param loop the event loop that polls this trigger
   * @param tunable the complex tunable to observe
   * @return a trigger that is true for polls where a descendant was tuned
   */
  public static Trigger tuned(Scheduler scheduler, EventLoop loop, ComplexTunable tunable) {
    requireNonNullParam(tunable, "tunable", "tuned");
    Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.TUNABLE_TRIGGERS_TUNED);
    return observe(scheduler, loop, () -> TunableRegistry.getTuneRevision(tunable));
  }

  private static Trigger observe(Scheduler scheduler, EventLoop loop, LongSupplier revision) {
    return new Trigger(
        scheduler,
        loop,
        new BooleanSupplier() {
          private long m_lastSeen = revision.getAsLong();

          @Override
          public boolean getAsBoolean() {
            long current = revision.getAsLong();
            boolean tuned = current != m_lastSeen;
            m_lastSeen = current;
            return tuned;
          }
        });
  }
}
