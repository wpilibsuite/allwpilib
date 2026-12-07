// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command2.button;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.function.BooleanSupplier;
import org.wpilib.command2.Command;
import org.wpilib.command2.CommandScheduler;
import org.wpilib.event.EventLoop;
import org.wpilib.math.filter.Debouncer;
import org.wpilib.math.filter.EdgeCounterFilter;

/**
 * This class provides an easy way to link commands to conditions.
 *
 * <p>For more information, see the WPILib <a
 * href="https://docs.wpilib.org/en/latest/docs/software/commandbased/commands-v2/binding-commands-to-triggers.html">binding
 * commands to triggers documentation</a>.
 *
 * <p>It is very easy to link a button to a command. For instance, you could link the trigger button
 * of a joystick to a "score" command.
 *
 * <p>Triggers can easily be composed for advanced functionality using the {@link
 * #and(BooleanSupplier)}, {@link #or(BooleanSupplier)}, {@link #negate()} operators.
 *
 * <table>
 * <caption>Positive trigger command bindings</caption>
 * <tr>
 * <th>Method</th>
 * <th>Schedules</th>
 * <th>Cancels on false</th>
 * </tr>
 * <tr>
 * <td>{@link #onTrue(Command)}</td>
 * <td>On a rising edge</td>
 * <td>No</td>
 * </tr>
 * <tr>
 * <td>{@link #ifTrue(Command)}</td>
 * <td>On every true poll</td>
 * <td>No</td>
 * </tr>
 * <tr>
 * <td>{@link #whileTrue(Command)}</td>
 * <td>On a rising edge</td>
 * <td>Yes</td>
 * </tr>
 * </table>
 *
 * <p>This class is provided by the Commands v2 VendorDep
 */
public class Trigger implements BooleanSupplier {
  /** Functional interface for the body of a trigger binding. */
  @FunctionalInterface
  private interface BindingBody {
    /**
     * Executes the body of the binding.
     *
     * @param previous The previous state of the condition.
     * @param current The current state of the condition.
     */
    void run(boolean previous, boolean current);
  }

  private final BooleanSupplier m_condition;
  private final EventLoop m_loop;

  /**
   * Creates a new trigger based on the given condition.
   *
   * @param loop The loop instance that polls this trigger.
   * @param condition the condition represented by this trigger
   */
  public Trigger(EventLoop loop, BooleanSupplier condition) {
    m_loop = requireNonNullParam(loop, "loop", "Trigger");
    m_condition = requireNonNullParam(condition, "condition", "Trigger");
  }

  /**
   * Creates a new trigger based on the given condition.
   *
   * <p>Polled by the default scheduler button loop.
   *
   * @param condition the condition represented by this trigger
   */
  public Trigger(BooleanSupplier condition) {
    this(CommandScheduler.getInstance().getDefaultButtonLoop(), condition);
  }

  /**
   * Adds a binding to the EventLoop.
   *
   * @param body The body of the binding to add.
   */
  private void addBinding(BindingBody body) {
    m_loop.bind(
        new Runnable() {
          private boolean m_previous = m_condition.getAsBoolean();

          @Override
          public void run() {
            boolean current = m_condition.getAsBoolean();

            body.run(m_previous, current);

            m_previous = current;
          }
        });
  }

  /**
   * Starts the command when the condition changes.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger onChange(Command command) {
    requireNonNullParam(command, "command", "onChange");
    addBinding(
        (previous, current) -> {
          if (previous != current) {
            CommandScheduler.getInstance().schedule(command);
          }
        });
    return this;
  }

  /**
   * Starts the given command whenever the condition changes from `false` to `true`.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger onTrue(Command command) {
    requireNonNullParam(command, "command", "onTrue");
    addBinding(
        (previous, current) -> {
          if (!previous && current) {
            CommandScheduler.getInstance().schedule(command);
          }
        });
    return this;
  }

  /**
   * Starts the given command on every event-loop poll where the condition is {@code true}.
   *
   * <p>This does not cancel the command when the condition becomes {@code false}; use {@link
   * #whileTrue(Command)} for that behavior. Scheduling an already-running command follows ordinary
   * scheduler behavior and does not restart it.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger ifTrue(Command command) {
    requireNonNullParam(command, "command", "ifTrue");
    addBinding(
        (previous, current) -> {
          if (current) {
            CommandScheduler.getInstance().schedule(command);
          }
        });
    return this;
  }

  /**
   * Starts the given command whenever the condition changes from `true` to `false`.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger onFalse(Command command) {
    requireNonNullParam(command, "command", "onFalse");
    addBinding(
        (previous, current) -> {
          if (previous && !current) {
            CommandScheduler.getInstance().schedule(command);
          }
        });
    return this;
  }

  /**
   * Starts the given command when the condition changes to `true` and cancels it when the condition
   * changes to `false`.
   *
   * <p>Doesn't re-start the command if it ends while the condition is still `true`. If the command
   * should restart, see {@link org.wpilib.command2.RepeatCommand}.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger whileTrue(Command command) {
    requireNonNullParam(command, "command", "whileTrue");
    addBinding(
        (previous, current) -> {
          if (!previous && current) {
            CommandScheduler.getInstance().schedule(command);
          } else if (previous && !current) {
            command.cancel();
          }
        });
    return this;
  }

  /**
   * Starts the given command when the condition changes to `false` and cancels it when the
   * condition changes to `true`.
   *
   * <p>Doesn't re-start the command if it ends while the condition is still `false`. If the command
   * should restart, see {@link org.wpilib.command2.RepeatCommand}.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger whileFalse(Command command) {
    requireNonNullParam(command, "command", "whileFalse");
    addBinding(
        (previous, current) -> {
          if (previous && !current) {
            CommandScheduler.getInstance().schedule(command);
          } else if (!previous && current) {
            command.cancel();
          }
        });
    return this;
  }

  /**
   * Toggles a command when the condition changes from `false` to `true`.
   *
   * @param command the command to toggle
   * @return this trigger, so calls can be chained
   */
  public Trigger toggleOnTrue(Command command) {
    requireNonNullParam(command, "command", "toggleOnTrue");
    addBinding(
        (previous, current) -> {
          if (!previous && current) {
            if (command.isScheduled()) {
              command.cancel();
            } else {
              CommandScheduler.getInstance().schedule(command);
            }
          }
        });
    return this;
  }

  /**
   * Toggles a command when the condition changes from `true` to `false`.
   *
   * @param command the command to toggle
   * @return this trigger, so calls can be chained
   */
  public Trigger toggleOnFalse(Command command) {
    requireNonNullParam(command, "command", "toggleOnFalse");
    addBinding(
        (previous, current) -> {
          if (previous && !current) {
            if (command.isScheduled()) {
              command.cancel();
            } else {
              CommandScheduler.getInstance().schedule(command);
            }
          }
        });
    return this;
  }

  @Override
  public boolean getAsBoolean() {
    return m_condition.getAsBoolean();
  }

  /**
   * Composes two triggers with logical AND.
   *
   * @param trigger the condition to compose with
   * @return A trigger which is active when both component triggers are active.
   */
  public Trigger and(BooleanSupplier trigger) {
    return new Trigger(m_loop, () -> m_condition.getAsBoolean() && trigger.getAsBoolean());
  }

  /**
   * Composes two triggers with logical OR.
   *
   * @param trigger the condition to compose with
   * @return A trigger which is active when either component trigger is active.
   */
  public Trigger or(BooleanSupplier trigger) {
    return new Trigger(m_loop, () -> m_condition.getAsBoolean() || trigger.getAsBoolean());
  }

  /**
   * Creates a new trigger that is active when this trigger is inactive, i.e. that acts as the
   * negation of this trigger.
   *
   * @return the negated trigger
   */
  public Trigger negate() {
    return new Trigger(m_loop, () -> !m_condition.getAsBoolean());
  }

  /**
   * Creates a new debounced trigger from this trigger - it will become active when this trigger has
   * been active for longer than the specified period.
   *
   * @param seconds The debounce period.
   * @return The debounced trigger (rising edges debounced only)
   */
  public Trigger debounce(double seconds) {
    return debounce(seconds, Debouncer.DebounceType.RISING);
  }

  /**
   * Creates a new debounced trigger from this trigger - it will become active when this trigger has
   * been active for longer than the specified period.
   *
   * @param seconds The debounce period.
   * @param type The debounce type.
   * @return The debounced trigger.
   */
  public Trigger debounce(double seconds, Debouncer.DebounceType type) {
    return new Trigger(
        m_loop,
        new BooleanSupplier() {
          final Debouncer m_debouncer = new Debouncer(seconds, type);

          @Override
          public boolean getAsBoolean() {
            return m_debouncer.calculate(m_condition.getAsBoolean());
          }
        });
  }

  /**
   * Creates a new multi-press trigger from this trigger - it will become active when this trigger
   * has been activated the required number of times within the specified time window.
   *
   * <p>This is useful for implementing "double-click" style functionality.
   *
   * <p>Input for this must be stable, consider using a Debouncer before this to avoid counting
   * noise as multiple presses.
   *
   * @param requiredPresses The number of presses required.
   * @param windowTime The number of seconds in which the presses must occur.
   * @return The multi-press trigger.
   */
  public Trigger multiPress(int requiredPresses, double windowTime) {
    return new Trigger(
        m_loop,
        new BooleanSupplier() {
          final EdgeCounterFilter m_edgeCounterFilter =
              new EdgeCounterFilter(requiredPresses, windowTime);

          @Override
          public boolean getAsBoolean() {
            return m_edgeCounterFilter.calculate(m_condition.getAsBoolean());
          }
        });
  }
}
