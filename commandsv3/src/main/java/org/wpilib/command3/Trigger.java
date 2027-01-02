// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_AND;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_BINDING_AUTONOMOUS;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_BINDING_COMMAND;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_BINDING_GLOBAL;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_BINDING_OPMODE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_BINDING_TELEOP;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_BINDING_UTILITY;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_DEBOUNCE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_FALLING_EDGE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_IF_TRUE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_MULTI_PRESS;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_NEGATE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_ON_FALSE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_ON_TRUE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_OR;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_RETRY_WHILE_FALSE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_RETRY_WHILE_TRUE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_RISING_EDGE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_SCOPE_AUTONOMOUS;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_SCOPE_COMMAND;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_SCOPE_GLOBAL;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_SCOPE_OPMODE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_SCOPE_TELEOP;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_SCOPE_UTILITY;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_TOGGLE_ON_FALSE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_TOGGLE_ON_TRUE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_WHILE_FALSE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.TRIGGER_WHILE_TRUE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.reportCountable;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.reportUsage;
import static org.wpilib.units.Units.Seconds;
import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.EnumMap;
import java.util.List;
import java.util.Map;
import java.util.function.BooleanSupplier;
import org.wpilib.event.EventLoop;
import org.wpilib.math.filter.Debouncer;
import org.wpilib.system.Timer;
import org.wpilib.units.measure.Time;

/**
 * Triggers allow users to specify conditions for when commands should run. Triggers can be set up
 * to read from joystick and controller buttons (eg {@link
 * org.wpilib.command3.button.CommandGamepad#faceDown()}) or be customized to read sensor values or
 * any other arbitrary true/false condition.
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
 * <tr>
 * <td>{@link #retryWhileTrue(Command)}</td>
 * <td>On every true poll</td>
 * <td>Yes</td>
 * </tr>
 * </table>
 *
 * <p>Trigger bindings created inside a running command will only be active while that command is
 * running. This is useful for defining trigger-based behavior only in a certain scope and avoids
 * needing to create dozens of global triggers. Any commands scheduled by these triggers will be
 * canceled when the enclosing command exits.
 *
 * <pre>{@code
 * Command shootWhileAiming = Command.noRequirements(co -> {
 *   turret.atTarget.onTrue(shooter.shootOnce());
 *   co.await(turret.lockOnGoal());
 * }).named("Shoot While Aiming");
 * controller.rightBumper().whileTrue(shootWhileAiming);
 * }</pre>
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
public class Trigger implements BooleanSupplier {
  private final BooleanSupplier m_condition;
  private final EventLoop m_loop;
  private final Scheduler m_scheduler;
  private final BindingScope m_lifetimeScope;

  /** The value of the signal before the most recent call to {@link #poll()}. May be null. */
  private Signal m_previousSignal;

  /** The value of the signal from the most recent call to {@link #poll()}. May be null. */
  private Signal m_cachedSignal;

  private final Map<BindingType, List<Binding>> m_bindings = new EnumMap<>(BindingType.class);
  private final Runnable m_eventLoopCallback = this::poll;

  /**
   * Represents the state of a signal: high or low. Used instead of a boolean for nullity on the
   * first run, when the previous signal value is undefined and unknown.
   */
  enum Signal {
    /** The signal is high. */
    HIGH,
    /** The signal is low. */
    LOW
  }

  /**
   * Creates a new trigger based on the given condition. Polled by the scheduler's {@link
   * Scheduler#getDefaultEventLoop() default event loop}.
   *
   * @param scheduler The scheduler that should execute triggered commands.
   * @param condition the condition represented by this trigger
   */
  public Trigger(Scheduler scheduler, BooleanSupplier condition) {
    this(
        requireNonNullParam(scheduler, "scheduler", "Trigger"),
        scheduler.getDefaultEventLoop(),
        requireNonNullParam(condition, "condition", "Trigger"));
  }

  /**
   * Creates a new trigger based on the given condition. Triggered commands are executed by the
   * {@link Scheduler#getDefault() default scheduler}.
   *
   * <p>Polled by the default scheduler button loop.
   *
   * @param condition the condition represented by this trigger
   */
  public Trigger(BooleanSupplier condition) {
    this(Scheduler.getDefault(), condition);
  }

  /**
   * Creates a new trigger based on the given condition.
   *
   * @param scheduler The scheduler that should execute triggered commands.
   * @param loop The event loop to poll the trigger.
   * @param condition the condition represented by this trigger
   */
  @SuppressWarnings("this-escape")
  public Trigger(Scheduler scheduler, EventLoop loop, BooleanSupplier condition) {
    m_scheduler = requireNonNullParam(scheduler, "scheduler", "Trigger");
    m_loop = requireNonNullParam(loop, "loop", "Trigger");
    m_condition = requireNonNullParam(condition, "condition", "Trigger");

    // Treat robot mode scopes as globals for the purposes of trigger object lifetimes.
    // Any bindings made to the trigger will still use the appropriate scopes, but this prevents
    // bugs where a trigger created in eg `autonomousStart()` and cached, then later rebound in
    // `teleopStart()`, would get removed from the scheduler _after_ the new binding was added in
    // `teleopStart()` due to start functions running _before_ `robotPeriodic()`.
    // This does open the possibility for these triggers to never be cleaned up, but robot mode
    // changes are so infrequent that it's not a big deal.
    var narrowestScope = BindingScope.createNarrowestScope(m_scheduler);

    // Usage reporting. We track both creation scopes (here) and binding scopes (in #addBinding)
    // to tell us where users are creating triggers and how they're being used.
    switch (narrowestScope) {
      case BindingScope.ForCommand _ -> reportUsage(TRIGGER_SCOPE_COMMAND);
      case BindingScope.ForOpmode _ -> reportUsage(TRIGGER_SCOPE_OPMODE);
      case BindingScope.AutonomousMode _ -> reportUsage(TRIGGER_SCOPE_AUTONOMOUS);
      case BindingScope.TeleopMode _ -> reportUsage(TRIGGER_SCOPE_TELEOP);
      case BindingScope.UtilityMode _ -> reportUsage(TRIGGER_SCOPE_UTILITY);
      case BindingScope.Global _ -> reportUsage(TRIGGER_SCOPE_GLOBAL);
    }

    m_lifetimeScope =
        switch (narrowestScope) {
          case BindingScope.RobotModeScope _ -> BindingScope.Global.INSTANCE;
          case BindingScope useMe -> useMe;
        };

    m_scheduler.addBoundTrigger(this);
    m_loop.bindWeak(m_eventLoopCallback);
  }

  /**
   * Starts the given command whenever the condition changes from `false` to `true`.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger onTrue(Command command) {
    requireNonNullParam(command, "command", "onTrue");
    addBinding(BindingType.SCHEDULE_ON_RISING_EDGE, command);

    reportUsage(TRIGGER_ON_TRUE);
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
    addBinding(BindingType.SCHEDULE_WHILE_HIGH, command);

    reportUsage(TRIGGER_IF_TRUE);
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
    addBinding(BindingType.SCHEDULE_ON_FALLING_EDGE, command);

    reportUsage(TRIGGER_ON_FALSE);
    return this;
  }

  /**
   * Starts the given command when the condition changes to `true` and cancels it when the condition
   * changes to `false`.
   *
   * <p>Unlike {@link #retryWhileTrue(Command)}, this does <strong>not</strong> restart the command
   * if it ends while the condition is still `true`.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger whileTrue(Command command) {
    requireNonNullParam(command, "command", "whileTrue");
    addBinding(BindingType.RUN_WHILE_HIGH, command);

    reportUsage(TRIGGER_WHILE_TRUE);
    return this;
  }

  /**
   * Starts the given command when the condition changes to `false` and cancels it when the
   * condition changes to `true`.
   *
   * <p>Unlike {@link #retryWhileFalse(Command)}, this does <strong>not</strong> restart the command
   * if it ends while the condition is still `false`.
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger whileFalse(Command command) {
    requireNonNullParam(command, "command", "whileFalse");
    addBinding(BindingType.RUN_WHILE_LOW, command);

    reportUsage(TRIGGER_WHILE_FALSE);
    return this;
  }

  /**
   * Starts the given command when the condition changes to `true` and cancels it when the condition
   * changes to `false`.
   *
   * <p>Unlike {@link #whileTrue(Command)}, the command is restarted if it ends while the condition
   * is still `true`. If the command stopped because it was interrupted, restarting it will
   * immediately interrupt the would-be interrupting command (if they have the same priority).
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger retryWhileTrue(Command command) {
    requireNonNullParam(command, "command", "retryWhileTrue");
    addBinding(BindingType.CONTINUOUSLY_SCHEDULE_WHILE_HIGH, command);

    reportUsage(TRIGGER_RETRY_WHILE_TRUE);
    return this;
  }

  /**
   * Starts the given command when the condition changes to `false` and cancels it when the
   * condition changes to `true`.
   *
   * <p>Unlike {@link #whileFalse(Command)}, the command is restarted if it ends while the condition
   * is still `false`. If the command stopped because it was interrupted, restarting it will
   * immediately interrupt the would-be interrupting command (if they have the same priority).
   *
   * @param command the command to start
   * @return this trigger, so calls can be chained
   */
  public Trigger retryWhileFalse(Command command) {
    requireNonNullParam(command, "command", "retryWhileFalse");
    addBinding(BindingType.CONTINUOUSLY_SCHEDULE_WHILE_LOW, command);

    reportUsage(TRIGGER_RETRY_WHILE_FALSE);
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
    addBinding(BindingType.TOGGLE_ON_RISING_EDGE, command);

    reportUsage(TRIGGER_TOGGLE_ON_TRUE);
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
    addBinding(BindingType.TOGGLE_ON_FALLING_EDGE, command);

    reportUsage(TRIGGER_TOGGLE_ON_FALSE);
    return this;
  }

  /**
   * Gets the boolean state of the trigger. Because triggers are checked when their event loop is
   * polled, which by default occurs when {@link Scheduler#run()} is called in user code, but may
   * differ for custom event loops, the state is only valid immediately after the event loop is
   * polled. If the underlying signal changes without a subsequent event loop poll, the return value
   * from {@code getAsBoolean()} may not agree with the result of checking the signal directly.
   *
   * <p>This method will always return {@code false} before being polled by an event loop.
   *
   * @return The state of the trigger.
   */
  @Override
  public boolean getAsBoolean() {
    return m_cachedSignal == Signal.HIGH;
  }

  /**
   * Composes two triggers with logical AND.
   *
   * @param trigger the condition to compose with
   * @return A trigger which is active when both component triggers are active.
   */
  public Trigger and(BooleanSupplier trigger) {
    reportUsage(TRIGGER_AND);
    return new Trigger(m_scheduler, m_loop, () -> getAsBoolean() && trigger.getAsBoolean());
  }

  /**
   * Composes two triggers with logical OR.
   *
   * @param trigger the condition to compose with
   * @return A trigger which is active when either component trigger is active.
   */
  public Trigger or(BooleanSupplier trigger) {
    reportUsage(TRIGGER_OR);
    return new Trigger(m_scheduler, m_loop, () -> getAsBoolean() || trigger.getAsBoolean());
  }

  /**
   * Creates a new trigger that is active when this trigger is inactive, i.e. that acts as the
   * negation of this trigger.
   *
   * @return the negated trigger
   */
  public Trigger negate() {
    reportUsage(TRIGGER_NEGATE);
    return new Trigger(m_scheduler, m_loop, () -> !getAsBoolean());
  }

  /**
   * Creates a new debounced trigger from this trigger - it will become active when this trigger has
   * been active for longer than the specified period.
   *
   * @param duration The debounce period.
   * @return The debounced trigger (rising edges debounced only)
   */
  public Trigger debounce(Time duration) {
    return debounce(duration, Debouncer.DebounceType.RISING);
  }

  /**
   * Creates a new debounced trigger from this trigger - the condition is filtered according to the
   * given {@link Debouncer.DebounceType} over the specified period.
   *
   * @param duration The debounce period.
   * @param type The debounce type.
   * @return The debounced trigger.
   */
  public Trigger debounce(Time duration, Debouncer.DebounceType type) {
    reportUsage(TRIGGER_DEBOUNCE);

    var debouncer = new Debouncer(duration.in(Seconds), type);
    return new Trigger(m_scheduler, m_loop, () -> debouncer.calculate(getAsBoolean()));
  }

  /**
   * Creates a trigger that activates on a rising edge of this trigger's signal. The rising edge
   * trigger is active in the same cycle that this trigger's condition is {@code true} while its
   * condition in the previous cycle was {@code false}. The resulting trigger will only be active
   * for that single cycle before going inactive again; therefore, {@link #onTrue(Command)} should
   * be used instead of {@link #whileTrue(Command)}, as commands bound using the latter method will
   * be immediately canceled after a single scheduler cycle.
   *
   * @return A rising edge trigger.
   */
  public Trigger risingEdge() {
    reportUsage(TRIGGER_RISING_EDGE);

    return new Trigger(
        m_scheduler, m_loop, () -> m_cachedSignal == Signal.HIGH && m_previousSignal == Signal.LOW);
  }

  /**
   * Creates a trigger that activates on a falling edge of this trigger's signal. The falling edge
   * trigger is active in the same cycle that this trigger's condition is {@code false} while its
   * condition in the previous cycle was {@code true}. The resulting trigger will only be active for
   * that single cycle before going inactive again; therefore, {@link #onTrue(Command)} should be
   * used instead of {@link #whileTrue(Command)}, as commands bound using the latter method will be
   * immediately canceled after a single scheduler cycle.
   *
   * @return A falling edge trigger.
   */
  public Trigger fallingEdge() {
    reportUsage(TRIGGER_FALLING_EDGE);

    return new Trigger(
        m_scheduler, m_loop, () -> m_cachedSignal == Signal.LOW && m_previousSignal == Signal.HIGH);
  }

  /**
   * Creates a trigger that activates when this trigger has at least {@code pressCount} rising edges
   * within the specified duration.
   *
   * @param pressCount The number of rising edges to require. If this is non-positive, the trigger
   *     will always be active.
   * @param duration The duration within which the rising edges must occur. If this is non-positive,
   *     the trigger will never activate.
   * @return A trigger that activates on multiple presses
   */
  public Trigger multiPress(int pressCount, Time duration) {
    requireNonNullParam(duration, "duration", "multiTap");

    reportUsage(TRIGGER_MULTI_PRESS);

    // Short circuits to avoid unnecessary state tracking and object allocations
    if (duration.baseUnitMagnitude() <= 0) {
      // A nonpositive window size can never be met
      return new Trigger(m_scheduler, m_loop, () -> false);
    } else if (pressCount <= 0) {
      // A nonpositive press count is always met
      return new Trigger(m_scheduler, m_loop, () -> true);
    }

    final double durationSeconds = duration.in(Seconds);

    return new Trigger(
        m_scheduler,
        m_loop,
        new BooleanSupplier() {
          // Note: unlike EdgeCounterFilter, this implementation tracks timestamps directly
          // and remains high even if the signal is low, just as long as the number of rising edges
          // meets the criteria. EdgeCounterFilter is only high when the requisite number of edges
          // have been seen _and_ the signal is high.
          private final Deque<Double> m_timestamps = new ArrayDeque<>();
          private boolean m_risingEdgeOccurred = false;

          @Override
          public boolean getAsBoolean() {
            if (m_cachedSignal == Signal.HIGH && m_previousSignal != Signal.HIGH) {
              if (!m_risingEdgeOccurred) {
                m_timestamps.addLast(Timer.getTimestamp());
                m_risingEdgeOccurred = true;
              }
            } else if (m_cachedSignal != Signal.HIGH) {
              m_risingEdgeOccurred = false;
            }

            double currentTime = Timer.getTimestamp();
            while (!m_timestamps.isEmpty()
                && currentTime - m_timestamps.peekFirst() > durationSeconds + 1e-9) {
              m_timestamps.removeFirst();
            }

            return m_timestamps.size() >= pressCount;
          }
        });
  }

  private void poll() {
    // Clear bindings that no longer need to run
    // This should always be checked, regardless of signal change, since bindings may be scoped
    // and those scopes may become inactive.
    clearStaleBindings();

    m_previousSignal = m_cachedSignal;
    m_cachedSignal = readSignal();

    // Always attempt to schedule bindings based on the current signal
    if (m_cachedSignal == Signal.HIGH) {
      scheduleBindings(BindingType.SCHEDULE_WHILE_HIGH);
      scheduleBindings(BindingType.CONTINUOUSLY_SCHEDULE_WHILE_HIGH);
    } else if (m_cachedSignal == Signal.LOW) {
      scheduleBindings(BindingType.CONTINUOUSLY_SCHEDULE_WHILE_LOW);
    }

    if (m_cachedSignal == m_previousSignal) {
      // No change in the signal. Nothing to do
      return;
    }

    if (m_cachedSignal == Signal.HIGH) {
      // Signal is now high when it wasn't before - a rising edge
      scheduleBindings(BindingType.SCHEDULE_ON_RISING_EDGE);
      scheduleBindings(BindingType.RUN_WHILE_HIGH);
      cancelBindings(BindingType.RUN_WHILE_LOW);
      cancelBindings(BindingType.CONTINUOUSLY_SCHEDULE_WHILE_LOW);
      toggleBindings(BindingType.TOGGLE_ON_RISING_EDGE);
    }

    if (m_cachedSignal == Signal.LOW) {
      // Signal is now low when it wasn't before - a falling edge
      scheduleBindings(BindingType.SCHEDULE_ON_FALLING_EDGE);
      scheduleBindings(BindingType.RUN_WHILE_LOW);
      cancelBindings(BindingType.RUN_WHILE_HIGH);
      cancelBindings(BindingType.CONTINUOUSLY_SCHEDULE_WHILE_HIGH);
      toggleBindings(BindingType.TOGGLE_ON_FALLING_EDGE);
    }
  }

  private Signal readSignal() {
    if (m_condition.getAsBoolean()) {
      return Signal.HIGH;
    } else {
      return Signal.LOW;
    }
  }

  /** Removes bindings in inactive scopes. Running commands tied to those bindings are canceled. */
  private void clearStaleBindings() {
    m_bindings.forEach(
        (_bindingType, bindings) -> {
          for (var iterator = bindings.iterator(); iterator.hasNext(); ) {
            var binding = iterator.next();
            if (binding.scope().active()) {
              // This binding's scope is still active, leave it running
              continue;
            }

            // The scope is no longer active. Remove the binding and immediately cancel its command.
            iterator.remove();
            m_scheduler.cancel(binding.command());
          }
        });
  }

  /**
   * Schedules all commands bound to the given binding type.
   *
   * @param bindingType the binding type to schedule
   */
  private void scheduleBindings(BindingType bindingType) {
    m_bindings.getOrDefault(bindingType, List.of()).forEach(m_scheduler::schedule);
  }

  /**
   * Cancels all commands bound to the given binding type.
   *
   * @param bindingType the binding type to cancel
   */
  private void cancelBindings(BindingType bindingType) {
    m_bindings
        .getOrDefault(bindingType, List.of())
        .forEach(binding -> m_scheduler.cancel(binding.command()));
  }

  /**
   * Toggles all commands bound to the given binding type. If a command is currently scheduled or
   * running, it will be canceled; otherwise, it will be scheduled.
   *
   * @param bindingType the binding type to toggle
   */
  private void toggleBindings(BindingType bindingType) {
    m_bindings
        .getOrDefault(bindingType, List.of())
        .forEach(
            binding -> {
              var command = binding.command();
              if (m_scheduler.isScheduledOrRunning(command)) {
                m_scheduler.cancel(command);
              } else {
                m_scheduler.schedule(binding);
              }
            });
  }

  /**
   * Package-private for testing. Reads the signal of the trigger as it was <i>after</i> the most
   * recent call to {@link #poll()}. May be null.
   *
   * @return The most recent signal.
   */
  Signal getCachedSignal() {
    return m_cachedSignal;
  }

  /**
   * Package-private for testing. Reads the signal of the trigger as it was <i>before</i> the most
   * recent call to {@link #poll()}. May be null.
   *
   * @return The previous signal.
   */
  Signal getPreviousSignal() {
    return m_previousSignal;
  }

  // package-private for Scheduler
  boolean isScopeActive() {
    return m_lifetimeScope.active();
  }

  // package-private for testing
  void addBinding(BindingScope scope, BindingType bindingType, Command command) {
    // Report binding scopes along with creation scopes. Creation scopes tell us where triggers are
    // created in user programs, while binding scopes tell us how they're used
    switch (scope) {
      case BindingScope.ForCommand _ -> reportCountable(TRIGGER_BINDING_COMMAND);
      case BindingScope.ForOpmode _ -> reportCountable(TRIGGER_BINDING_OPMODE);
      case BindingScope.AutonomousMode _ -> reportCountable(TRIGGER_BINDING_AUTONOMOUS);
      case BindingScope.TeleopMode _ -> reportCountable(TRIGGER_BINDING_TELEOP);
      case BindingScope.UtilityMode _ -> reportCountable(TRIGGER_BINDING_UTILITY);
      case BindingScope.Global _ -> reportCountable(TRIGGER_BINDING_GLOBAL);
    }

    // Note: we use a throwable here instead of Thread.currentThread().getStackTrace() for easier
    //       stack frame filtering and modification.
    m_bindings
        .computeIfAbsent(bindingType, _k -> new ArrayList<>())
        .add(new Binding(scope, bindingType, command, new Throwable()));
  }

  private void addBinding(BindingType bindingType, Command command) {
    var scope = BindingScope.createNarrowestScope(m_scheduler);
    addBinding(scope, bindingType, command);
  }
}
