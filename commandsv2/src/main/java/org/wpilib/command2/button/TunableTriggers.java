// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command2.button;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.function.LongSupplier;
import org.wpilib.command2.CommandScheduler;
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
 * <p>Use {@link Trigger#ifTrue(org.wpilib.command2.Command)} to react to every poll containing a
 * tune. {@link Trigger#onTrue(org.wpilib.command2.Command)} keeps ordinary rising-edge semantics
 * and merges consecutive {@code true} polls.
 *
 * <pre>{@code
 * TunableTriggers.tuned(kP).ifTrue(applyGainsCommand);
 *
 * TunableTriggers.tuned(kP)
 *     .or(TunableTriggers.tuned(kI))
 *     .or(TunableTriggers.tuned(kD))
 *     .ifTrue(applyGainsCommand);
 * }</pre>
 *
 * <p>Triggers created with an explicit {@link EventLoop} are only updated when that loop is polled
 * by its owner. Command scheduling still follows {@link CommandScheduler} rules.
 */
public final class TunableTriggers {
  private TunableTriggers() {
    throw new UnsupportedOperationException("This is a utility class!");
  }

  /**
   * Creates a trigger for detecting backend-applied tunes to a tunable.
   *
   * <p>The trigger is polled by {@link CommandScheduler#getDefaultButtonLoop()}.
   *
   * @param tunable the tunable to observe; the returned trigger does not copy it
   * @return a trigger that is true for polls where this observer detected a new tuning revision
   */
  public static Trigger tuned(TunableBase tunable) {
    return tuned(CommandScheduler.getInstance().getDefaultButtonLoop(), tunable);
  }

  /**
   * Creates a trigger for detecting backend-applied tunes to a tunable.
   *
   * <p>The supplied event loop must be polled by its owner.
   *
   * @param loop the event loop that polls this trigger
   * @param tunable the tunable to observe; the returned trigger does not copy it
   * @return a trigger that is true for polls where this observer detected a new tuning revision
   */
  public static Trigger tuned(EventLoop loop, TunableBase tunable) {
    requireNonNullParam(tunable, "tunable", "tuned");
    return observe(loop, () -> TunableRegistry.getTuneRevision(tunable));
  }

  /**
   * Creates a trigger for backend-applied tunes to any published descendant of a complex tunable.
   *
   * @param tunable the complex tunable to observe
   * @return a trigger polled by {@link CommandScheduler#getDefaultButtonLoop()}
   */
  public static Trigger tuned(ComplexTunable tunable) {
    return tuned(CommandScheduler.getInstance().getDefaultButtonLoop(), tunable);
  }

  /**
   * Creates a trigger for backend-applied tunes to any published descendant of a complex tunable.
   *
   * @param loop the event loop that polls this trigger
   * @param tunable the complex tunable to observe
   * @return a trigger that is true for polls where a descendant was tuned
   */
  public static Trigger tuned(EventLoop loop, ComplexTunable tunable) {
    requireNonNullParam(tunable, "tunable", "tuned");
    return observe(loop, () -> TunableRegistry.getTuneRevision(tunable));
  }

  private static Trigger observe(EventLoop loop, LongSupplier revision) {
    requireNonNullParam(loop, "loop", "tuned");
    // Sample once per poll so every binding sees the same result.
    class Observer implements Runnable {
      private long m_lastSeen = revision.getAsLong();
      private boolean m_tuned;

      @Override
      public void run() {
        long current = revision.getAsLong();
        m_tuned = current != m_lastSeen;
        m_lastSeen = current;
      }
    }

    var observer = new Observer();
    loop.bindWeak(observer);
    return new Trigger(loop, () -> observer.m_tuned);
  }
}
