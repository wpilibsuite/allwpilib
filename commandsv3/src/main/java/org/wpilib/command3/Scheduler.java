// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.wpilib.command3.internal.Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_AUTONOMOUS_MODE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_FOR_COMMAND;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_FOR_OPMODE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_GLOBAL;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_TELEOP_MODE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.DEFAULT_COMMAND_SCOPE_UTILITY_MODE;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.reportCountable;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.reportUsage;
import static org.wpilib.units.Units.Milliseconds;
import static org.wpilib.units.Units.Nanoseconds;

import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.SequencedMap;
import java.util.SequencedSet;
import java.util.Set;
import java.util.Stack;
import java.util.function.Consumer;
import java.util.stream.Collectors;
import org.wpilib.annotation.NoDiscard;
import org.wpilib.command3.Scheduler.ScheduleResult.AlreadyRunning;
import org.wpilib.command3.Scheduler.ScheduleResult.LowerPriorityThanQueuedCommand;
import org.wpilib.command3.Scheduler.ScheduleResult.LowerPriorityThanRunningCommand;
import org.wpilib.command3.Scheduler.ScheduleResult.RequiresUnsafeMechanisms;
import org.wpilib.command3.Scheduler.ScheduleResult.Success;
import org.wpilib.command3.button.CommandGenericHID;
import org.wpilib.command3.internal.Commandsv3UsageReporting;
import org.wpilib.command3.proto.SchedulerProto;
import org.wpilib.event.EventLoop;
import org.wpilib.framework.TimedRobot;
import org.wpilib.system.RobotController;
import org.wpilib.util.ErrorMessages;
import org.wpilib.util.UsageReporting;
import org.wpilib.util.protobuf.ProtobufSerializable;

/**
 * Manages the lifecycles of {@link Coroutine}-based {@link Command Commands}. Commands may be
 * scheduled directly using {@link #schedule(Command)}, or be bound to {@link Trigger Triggers} to
 * automatically handle scheduling and cancellation based on internal or external events. User code
 * is responsible for calling {@link #run()} periodically to update trigger conditions and execute
 * scheduled commands. Most often, this is done by overriding {@link TimedRobot#robotPeriodic()} to
 * include a call to {@code Scheduler.getDefault().run()}:
 *
 * <pre>{@code
 * public class Robot extends TimedRobot {
 *   @Override
 *   public void robotPeriodic() {
 *     // Update the scheduler on every loop
 *     Scheduler.getDefault().run();
 *   }
 * }
 * }</pre>
 *
 * <h2>Danger</h2>
 *
 * <p>The scheduler <i>must</i> be used in a single-threaded program. Commands must be scheduled and
 * canceled by the same thread that runs the scheduler, and cannot be run in a virtual thread.
 *
 * <p><strong>Using the commands framework in a multithreaded environment can cause crashes in the
 * Java virtual machine at any time, including on an official field during a match.</strong> The
 * Java JIT compilers make assumptions that rely on coroutines being used on a single thread.
 * Breaking those assumptions can cause incorrect JIT code to be generated with undefined behavior,
 * potentially causing control issues or crashes deep in JIT-generated native code.
 *
 * <p><strong>Normal concurrency constructs like locks, atomic references, and synchronized blocks
 * or methods cannot save you.</strong>
 *
 * <h2>Lifecycle</h2>
 *
 * <p>The {@link #run()} method runs eight steps:
 *
 * <ol>
 *   <li>Cancel any commands bound to scopes that have gone inactive, such as having been scheduled
 *       in an opmode that's no longer selected on the driverstation.
 *   <li>Drop retention for triggers whose creation scopes have gone inactive, such as being
 *       constructed in an opmode that's no longer selected on the driverstation.
 *   <li>Cancel any commands that require mechanisms that are not controllable while the robot is
 *       disabled.
 *   <li>Call {@link #sideload(Consumer) periodic sideload functions}.
 *   <li>Poll all registered triggers to queue and cancel commands.
 *   <li>Queue default commands for any mechanisms without a running command. The queued commands
 *       can be superseded by any manual scheduling or commands scheduled by triggers in the next
 *       run.
 *   <li>Start all queued commands. This happens after all triggers are checked in case multiple
 *       commands with conflicting requirements are queued in the same update; the last command to
 *       be queued takes precedence over the rest.
 *   <li>Loop over all running commands, mounting and calling each in turn until they either exit or
 *       call {@link Coroutine#yield()}. Commands run in the order in which they were scheduled.
 * </ol>
 *
 * <h2>Telemetry</h2>
 *
 * <p>There are two mechanisms for telemetry for a scheduler. A protobuf serializer can be used to
 * take a snapshot of a scheduler instance, and report what commands are queued (scheduled but have
 * not yet started to run), commands that are running (along with timing data for each command), and
 * total time spent in the most recent {@link #run()} call. However, it cannot detect one-shot
 * commands that are scheduled, run, and complete all in a single {@code run()} invocation -
 * effectively, commands that never call {@link Coroutine#yield()} are invisible.
 *
 * <p>A second telemetry mechanism is provided by {@link #addEventListener(Consumer)}. The scheduler
 * will issue events to all registered listeners when certain events occur (see {@link
 * SchedulerEvent} for all event types). These events are emitted immediately and can be used to
 * detect lifecycle events for all commands, including one-shots that would be invisible to the
 * protobuf serializer. However, it is up to the user to log those events themselves.
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
public final class Scheduler implements ProtobufSerializable {
  private static int instances;

  /**
   * The default command bindings for each mechanism. Binding lists are ordered by priority; the
   * last element in the list is the highest priority default command to be used. Bindings need to
   * be periodically checked and removed when they're inactive.
   */
  private final Map<Mechanism, List<Binding>> m_defaultCommandBindings = new LinkedHashMap<>();

  /**
   * All bindings attached to this scheduler. This lets us cancel commands tied to scopes that go
   * inactive. Bindings need to be periodically checked and removed when they're inactive.
   */
  private final Collection<Binding> m_activeBindings = new ArrayList<>();

  /** Triggers with active command bindings that must not be allowed to be garbage collected. */
  private final Set<Trigger> m_boundTriggers = new HashSet<>();

  /** The set of commands scheduled since the start of the previous run. */
  private final SequencedSet<CommandState> m_queuedToRun = new LinkedHashSet<>();

  /**
   * The states of all running commands (does not include on deck commands). We preserve insertion
   * order to guarantee that child commands run after their parents.
   */
  private final SequencedMap<Command, CommandState> m_runningCommands = new LinkedHashMap<>();

  /**
   * The stack of currently executing commands. Child commands are pushed onto the stack and popped
   * when they complete. Use {@link #currentState()} and {@link #currentCommand()} to get the
   * currently executing command or its state.
   */
  private final Stack<CommandState> m_currentCommandAncestry = new Stack<>();

  /** The periodic callbacks to run, outside of the command structure. */
  private final List<PeriodicCallback> m_periodicCallbacks = new ArrayList<>();

  /** Event loop for trigger bindings. */
  private final EventLoop m_eventLoop = new EventLoop();

  /** The scope for continuations to yield to. */
  private final ContinuationScope m_scope = new ContinuationScope("coroutine commands");

  /** Represents a single periodic callback. Stores a coroutine and its scope. */
  private record PeriodicCallback(BindingScope scope, Coroutine coroutine) {}

  // Telemetry
  /** Protobuf serializer for a scheduler. */
  public static final SchedulerProto proto = new SchedulerProto();

  private double m_lastRunTimeMs = -1;

  private final Set<Consumer<? super SchedulerEvent>> m_eventListeners = new LinkedHashSet<>();

  /** The default scheduler instance. */
  private static final Scheduler s_defaultScheduler = new Scheduler();

  /**
   * Gets the default scheduler instance for use in a robot program. Unless otherwise specified,
   * triggers and mechanisms will be registered with the default scheduler and require the default
   * scheduler to run. However, triggers and mechanisms can be constructed to be registered with a
   * specific scheduler instance, which may be useful for isolation for unit tests.
   *
   * @return the default scheduler instance.
   */
  @NoDiscard
  public static Scheduler getDefault() {
    return s_defaultScheduler;
  }

  /**
   * Creates a new scheduler object. Note that most built-in constructs like {@link Trigger} and
   * {@link CommandGenericHID} will use the {@link #getDefault() default scheduler instance} unless
   * they were explicitly constructed with a different scheduler instance. Teams should use the
   * default instance for convenience; however, new scheduler instances can be useful for unit
   * tests.
   *
   * @return a new scheduler instance that is independent of the default scheduler instance.
   */
  @NoDiscard
  public static Scheduler createIndependentScheduler() {
    reportCountable(Commandsv3UsageReporting.CREATE_INDEPENDENT_SCHEDULER);
    return new Scheduler();
  }

  /** Private constructor. Use static factory methods or the default scheduler instance. */
  private Scheduler() {
    instances++;
    UsageReporting.reportUsage("CommandV3Scheduler", String.valueOf(instances));
  }

  /**
   * Sets the default command for a mechanism. The command must require that mechanism and cannot
   * require any other mechanisms. If another default command has already been set for this
   * mechanism, the one provided will supersede it.
   *
   * <p>If this is called inside a running opmode or in a running command, the default command
   * setting will only apply while that opmode or command is active. When the opmode or command
   * exits, the previous default command setting will be restored.
   *
   * <p>Commands running as default commands may call this method to change their mechanism's
   * default command on the fly. The new default command will take effect at the end of the
   * scheduler's loop cycle.
   *
   * @param mechanism the mechanism for which to set the default command
   * @param defaultCommand the default command to execute on the mechanism
   * @throws IllegalArgumentException if the command does not meet the requirements for being a
   *     default command
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public void setDefaultCommand(Mechanism mechanism, Command defaultCommand) {
    if (!defaultCommand.requires(mechanism)) {
      throw new IllegalArgumentException(
          "A mechanism's default command must require that mechanism");
    }

    if (defaultCommand.requirements().size() > 1) {
      throw new IllegalArgumentException(
          "A mechanism's default command cannot require other mechanisms");
    }

    var currentCommand = currentCommand();
    BindingScope scope = BindingScope.createNarrowestScope(this);

    // usage reporting
    switch (scope) {
      case BindingScope.ForCommand _ -> reportCountable(DEFAULT_COMMAND_SCOPE_FOR_COMMAND);
      case BindingScope.ForOpmode _ -> reportCountable(DEFAULT_COMMAND_SCOPE_FOR_OPMODE);
      case BindingScope.Global _ -> reportCountable(DEFAULT_COMMAND_SCOPE_GLOBAL);
      case BindingScope.AutonomousMode _ -> reportCountable(DEFAULT_COMMAND_SCOPE_AUTONOMOUS_MODE);
      case BindingScope.TeleopMode _ -> reportCountable(DEFAULT_COMMAND_SCOPE_TELEOP_MODE);
      case BindingScope.UtilityMode _ -> reportCountable(DEFAULT_COMMAND_SCOPE_UTILITY_MODE);
    }

    var binding =
        new Binding(
            scope, BindingType.CONTINUOUSLY_SCHEDULE_WHILE_HIGH, defaultCommand, new Throwable());

    var currentDefaultCommand = getDefaultCommandFor(mechanism);
    m_defaultCommandBindings.computeIfAbsent(mechanism, k -> new ArrayList<>()).add(binding);

    if (currentCommand != null && currentCommand != currentDefaultCommand) {
      // User called `setDefaultCommand` inside another command.
      // Immediately reprocess the default commands for this mechanism to ensure it's in sync with
      // the rest of the commands in the scheduler. This is required because we normally schedule
      // the default commands at the start of the scheduler `run()` method, so the new default
      // command wouldn't be handled until the next run (i.e., the previous default command would
      // still be active for the current iteration)
      //
      // Note that we cannot do this if the current default command is the caller because commands
      // cannot be canceled while mounted.
      processDefaultCommands(mechanism);
    }
  }

  /**
   * Gets the default command currently used for a mechanism.
   *
   * @param mechanism The mechanism
   * @return The default command, or null if no default command was ever set
   */
  public Command getDefaultCommandFor(Mechanism mechanism) {
    var bindings = m_defaultCommandBindings.getOrDefault(mechanism, Collections.emptyList());
    if (bindings.isEmpty()) {
      return null;
    }

    return bindings.getLast().command();
  }

  // package-private helper for unit test access
  List<Binding> getDefaultCommandBindingsFor(Mechanism mechanism) {
    return m_defaultCommandBindings.getOrDefault(mechanism, Collections.emptyList());
  }

  /**
   * Adds a callback to run as part of the scheduler. The callback should not manipulate or control
   * any mechanisms, but can be used to log information, update data (such as simulations or LED
   * data buffers), or perform some other helpful task. The callback is responsible for managing its
   * own control flow and end conditions. If you want to run a single task periodically for the
   * entire lifespan of the scheduler, use {@link #addPeriodic(Runnable)}.
   *
   * <p><strong>Note:</strong> Like commands, any loops in the callback must appropriately yield
   * control back to the scheduler with {@link Coroutine#yield} or risk stalling your program in an
   * unrecoverable infinite loop!
   *
   * <p>The coroutines provided to sideloaded functions will not cancel themselves if a fork or
   * await call fails. This allows user code the opportunity to recover from a failure. You can opt
   * into canceling the coroutine if a fork or await call fails by calling {@link
   * Coroutine#setCancelOnForkFailure(boolean)}.
   *
   * @param callback the callback to sideload
   * @see #addPeriodic(Runnable)
   */
  public void sideload(Consumer<Coroutine> callback) {
    var coroutine = new Coroutine(this, m_scope, callback);
    // Sideloaded functions shouldn't be canceled if a command can't be forked. The default behavior
    // should allow user code the opportunity to recover from a failure. This differs from
    // coroutines issued to commands, which should fail by default to prevent unexpected robot state
    coroutine.setCancelOnForkFailure(false);

    var scope = BindingScope.createNarrowestScope(this);
    m_periodicCallbacks.add(new PeriodicCallback(scope, coroutine));

    reportUsage(Commandsv3UsageReporting.SCHEDULER_SIDELOAD);
  }

  /**
   * Adds a periodic callback to run as part of the scheduler. The callback should not manipulate or
   * control any mechanisms, but can be used to log information, update data (such as simulations or
   * LED data buffers), or perform some other helpful task.
   *
   * <p>For example:
   *
   * <pre>{@code
   * scheduler.addPeriodic(() -> leds.setData(ledDataBuffer));
   * scheduler.addPeriodic(() -> {
   *   Telemetry.log("X", getX());
   *   Telemetry.log("Y", getY());
   * });
   * }</pre>
   *
   * <p>{@code addPeriodic} is a convenience method that is identical to using {@link
   * #sideload(Consumer)} with an unending {@code while} loop:
   *
   * <pre>{@code
   * // An addPeriodic call:
   * scheduler.addPeriodic(() -> leds.setData(ledDataBuffer));
   *
   * // Is equivalent to this sideload call:
   * scheduler.sideload(coroutine -> {
   *   while (true) {
   *     leds.setData(ledDataBuffer)
   *     coroutine.yield();
   *   }
   * });
   * }</pre>
   *
   * @param callback the periodic function to run
   * @see #sideload(Consumer)
   */
  public void addPeriodic(Runnable callback) {
    sideload(
        coroutine -> {
          while (true) {
            callback.run();
            coroutine.yield();
          }
        });

    // note: Scheduler/Sideload will also be reported
    reportUsage(Commandsv3UsageReporting.SCHEDULER_ADD_PERIODIC);
  }

  /**
   * Represents possible results of a command scheduling attempt. These can be used either as
   * concrete results after a command was attempted to be scheduled, or as predictive results when
   * checking if a command can be scheduled before committing to it.
   */
  public sealed interface ScheduleResult {
    /**
     * The command that was attempted to be scheduled.
     *
     * @return the command that was attempted to be scheduled
     */
    Command command();

    /**
     * Whether the scheduling attempt was successful.
     *
     * @return true if the scheduling attempt was successful, false if it failed
     */
    boolean successful();

    /** Common interface for successful scheduling attempts. */
    sealed interface Successful extends ScheduleResult {
      @Override
      default boolean successful() {
        return true;
      }

      /**
       * Gets the run ID assigned to the scheduled command when it was scheduled. If a successful
       * scheduling result is created when checking if a command can be scheduled - but without
       * actually scheduling that command - this will always return {@code 0}. Otherwise, a nonzero
       * run ID will always be returned for a successfully scheduled command, even a one-shot
       * command, guaranteeing that user code can always observe a run ID even if {@link
       * Scheduler#runId(Command)} returns {@code 0} for that command.
       *
       * @return the run ID assigned to the scheduled command
       */
      int runId();
    }

    /** Common interface for failed scheduling attempts. */
    sealed interface Failure extends ScheduleResult {
      @Override
      default boolean successful() {
        return false;
      }
    }

    /**
     * A successful scheduling attempt.
     *
     * @param command the command that was successfully scheduled
     * @param runId the run ID assigned to the scheduled command
     */
    record Success(Command command, int runId) implements Successful {}

    /**
     * A scheduling attempt that was redundant because the command was already running.
     *
     * @param command the command that was attempted to be scheduled
     * @param runId the run ID assigned to the command when it was originally scheduled
     */
    record AlreadyRunning(Command command, int runId) implements Successful {
      /**
       * Gets the run ID assigned to the command when it was originally scheduled.
       *
       * @return the run ID assigned to the scheduled command
       */
      @Override
      public int runId() {
        return runId;
      }
    }

    /**
     * A scheduling attempt that failed because the command was lower priority than a running
     * command with shared requirements.
     *
     * @param command the command that failed to be scheduled
     * @param alreadyRunning the running command that prevented the command from being scheduled
     */
    record LowerPriorityThanRunningCommand(Command command, Command alreadyRunning)
        implements Failure {}

    /**
     * A scheduling attempt that failed because the command was lower priority than a queued command
     * with shared requirements.
     *
     * @param command the command that failed to be scheduled
     * @param queuedCommand the queued command that prevented the command from being scheduled
     */
    record LowerPriorityThanQueuedCommand(Command command, Command queuedCommand)
        implements Failure {}

    /**
     * A scheduling attempt that failed because the robot is in a disabled state and it requires one
     * or more mechanisms that are not {@link Mechanism#controllableDuringDisabled() controllable
     * during disabled}.
     *
     * @param command the command that failed to be scheduled
     * @param unsafeMechanisms the uncontrollable mechanisms
     */
    record RequiresUnsafeMechanisms(Command command, Collection<Mechanism> unsafeMechanisms)
        implements Failure {}
  }

  /**
   * Checks if a command is able to be scheduled. Returns one of the following states:
   *
   * <ul>
   *   <li>{@link AlreadyRunning} if the command is already scheduled or running.
   *   <li>{@link Success} if the command is not already scheduled or running and does not conflict
   *       with any other scheduled or running commands. The associated {@link
   *       ScheduleResult.Successful#runId() run ID} will be 0, rather than an actual run ID,
   *       because the command will not have actually been scheduled and received an ID.
   *   <li>{@link LowerPriorityThanRunningCommand} if the command has a lower priority than a
   *       running command that shares requirements
   *   <li>{@link LowerPriorityThanQueuedCommand} if the command has a lower priority than a queued
   *       command that shares requirements
   *   <li>{@link RequiresUnsafeMechanisms} if the command requires mechanisms that are not
   *       controllable when the robot is disabled.
   * </ul>
   *
   * @param command The command to check. Cannot be null.
   * @return A schedule result indicating the schedulability of the command.
   */
  @NoDiscard
  public ScheduleResult isSchedulable(Command command) {
    ErrorMessages.requireNonNullParam(command, "command", "isSchedulable");

    int id = runId(command);
    if (id != 0) {
      return new AlreadyRunning(command, id);
    }

    if (!RobotStateFetcher.getFetcher().isEnabled()) {
      Set<Mechanism> uncontrollables = new HashSet<>();
      for (var mechanism : command.requirements()) {
        if (!mechanism.controllableDuringDisabled()) {
          uncontrollables.add(mechanism);
        }
      }

      if (!uncontrollables.isEmpty()) {
        return new RequiresUnsafeMechanisms(command, uncontrollables);
      }
    }

    return isSchedulableFromPriority(command, currentState());
  }

  // similar to isSchedulable(Command), but used internally for processing bindings
  // that may have command scopes.
  private ScheduleResult isSchedulable(Binding binding) {
    var command = binding.command();

    int id = runId(command);
    if (id != 0) {
      return new AlreadyRunning(command, id);
    }

    if (!RobotStateFetcher.getFetcher().isEnabled()) {
      var uncontrollables =
          command.requirements().stream()
              .filter(mechanism -> !mechanism.controllableDuringDisabled())
              .collect(Collectors.toSet());

      if (!uncontrollables.isEmpty()) {
        return new RequiresUnsafeMechanisms(command, uncontrollables);
      }
    }

    CommandState parentState =
        (binding.scope() instanceof BindingScope.ForCommand(Scheduler _, Command parent))
            ? m_runningCommands.get(parent)
            : currentState();

    return isSchedulableFromPriority(command, parentState);
  }

  private Scheduler.ScheduleResult isSchedulableFromPriority(
      Command command, CommandState parentState) {
    var running = m_runningCommands.values();
    Command conflict = lowerPriorityThanConflictingCommands(command, parentState, running);
    if (conflict != null) {
      return new LowerPriorityThanRunningCommand(command, conflict);
    }

    conflict = lowerPriorityThanConflictingCommands(command, parentState, m_queuedToRun);
    if (conflict != null) {
      return new LowerPriorityThanQueuedCommand(command, conflict);
    }

    return new Success(command, 0);
  }

  /**
   * Schedules a command to run. If one command schedules another (a "parent" and "child"), the
   * child command will be canceled when the parent command completes. It is not possible to fork a
   * child command and have it live longer than its parent.
   *
   * <p>Does nothing if the command is already scheduled or running, or requires at least one
   * mechanism already used by a higher priority command.
   *
   * <p>For purposes of scheduling, a child command is considered to have a priority equal to the
   * highest priority in its scheduling hierarchy. For example, if a parent command with priority 10
   * schedules a child command with priority 5, the child command will be treated as having a
   * priority of 10 and will interrupt any conflicting command with a priority of 10 or lower,
   * rather than the usual 5.
   *
   * @param command the command to schedule
   * @return the result of the scheduling attempt. See {@link ScheduleResult} for details.
   * @throws IllegalArgumentException if scheduled by a command composition that has already
   *     scheduled another command that shares at least one required mechanism
   */
  // Implementation detail: a child command will immediately start running when scheduled by a
  // parent command, skipping the queue entirely. This avoids dead loop cycles where a parent
  // schedules a child, appending it to the queue, then waits for the next cycle to pick it up and
  // start it. With deeply nested commands, dead loops could quickly to add up and cause the
  // innermost commands that actually _do_ something to start running hundreds of milliseconds after
  // their root ancestor was scheduled.
  public ScheduleResult schedule(Command command) {
    // Get the narrowest binding scope.
    // This prevents commands from outliving the opmodes that scheduled them, or from outliving
    // their parents (eg if someone writes a command that manually calls schedule(Command) instead
    // of using triggers to do so).
    BindingScope scope = BindingScope.createNarrowestScope(this);

    // Note: This method is not used by the framework (we use `schedule(Binding)` instead),
    //       so any calls to it must therefore be from user code and thus of interest for usage
    //       reporting. The only exception is commands scheduled by their tunable implementation,
    //       but we expect that to occur only rarely, if at all, in a competition match
    switch (scope) {
      case BindingScope.ForCommand _ ->
          reportUsage(Commandsv3UsageReporting.SCHEDULE_SCOPE_COMMAND);
      case BindingScope.ForOpmode _ -> reportUsage(Commandsv3UsageReporting.SCHEDULE_SCOPE_OPMODE);
      case BindingScope.AutonomousMode _ ->
          reportUsage(Commandsv3UsageReporting.SCHEDULER_SCOPE_AUTO);
      case BindingScope.TeleopMode _ ->
          reportUsage(Commandsv3UsageReporting.SCHEDULER_SCOPE_TELEOP);
      case BindingScope.UtilityMode _ ->
          reportUsage(Commandsv3UsageReporting.SCHEDULER_SCOPE_UTILITY);
      case BindingScope.Global _ -> reportUsage(Commandsv3UsageReporting.SCHEDULE_SCOPE_GLOBAL);
    }

    // Note: we use a throwable here instead of Thread.currentThread().getStackTrace() for easier
    //       stack frame filtering and modification.
    var binding = new Binding(scope, BindingType.IMMEDIATE, command, new Throwable());

    return schedule(binding);
  }

  // Package-private for use by Trigger
  ScheduleResult schedule(Binding binding) {
    var command = binding.command();

    var result = isSchedulable(binding);
    if (!(result instanceof Success)) {
      // We check specifically for Success, instead of `successful()`, because only a Success
      // indicates that the command can actually go through the scheduling process. AlreadyRunning
      // means what it says on the tin, and it would be incorrect to run the command back through
      // the scheduling process.
      return result;
    }

    if (!(binding.scope() instanceof BindingScope.ForCommand)) {
      // Track this binding so we can disable it when it's out of scope.
      // Note that, even though triggers can clean themselves up, commands that are manually
      // scheduled cannot do the same, so we have to track them in the scheduler.

      // We don't bother tracking command-scoped bindings; the bound command will already be
      // cleaned up in the same cycle that the parent command exits, so this would attempt to
      // double-cancel a child command across two cycles (once when the parent exits, and then in
      // the next cycle in cancelStaleBindings). That would cause problems if the command object
      // is immediately rescheduled as cancelStaleBindings would immediately cancel the new run
      m_activeBindings.add(binding);
    }

    // Evict conflicting on-deck commands
    // We check above if the input command is lower priority than any of these,
    // so at this point we're guaranteed to be >= priority than anything already on deck
    evictConflictingOnDeckCommands(command);

    // If the binding is scoped to a particular command, that command is the parent. If we're in the
    // middle of a run cycle and running commands, the parent is whatever command is currently
    // running. Otherwise, there is no parent command.
    var parentState =
        binding.scope() instanceof BindingScope.ForCommand scope
            ? m_runningCommands.get(scope.command())
            : currentState();
    var state = new CommandState(command, parentState, buildCoroutine(command), binding);

    emitScheduledEvent(command);

    var current = currentState();
    if (current != null) {
      // Scheduling a child command while running. Start it immediately instead of waiting a full
      // cycle. This prevents issues with deeply nested command groups taking many scheduler cycles
      // to start running the commands that actually _do_ things
      evictConflictingRunningCommands(state);
      m_runningCommands.put(command, state);
      runCommand(state);

      // The command may have had a descendant fail to fork or have been manually canceled by
      // a descendant. That cancellation will have removed this one from the running set, but
      // we need to manually halt it to ensure it doesn't continue running.
      if (!m_runningCommands.containsKey(current.command()) && current.coroutine().isMounted()) {
        current.coroutine().requestCancellation();
      }
    } else {
      // Scheduling outside a command, add it to the pending set. If it's not overridden by another
      // conflicting command being scheduled in the same scheduler loop, it'll be promoted and
      // start to run when #runCommands() is called
      m_queuedToRun.add(state);
    }

    return new Success(command, state.id());
  }

  /**
   * Checks if a command conflicts with and is a lower priority than any running command. Used when
   * determining if the command can be scheduled.
   *
   * @return The conflicting command, or null if there is no conflict
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  private Command lowerPriorityThanConflictingCommands(
      Command command, CommandState parentState, Collection<CommandState> checkAgainst) {
    int maxAncestorPriority =
        (parentState != null)
            ? Math.max(command.priority(), parentState.effectivePriority())
            : command.priority();

    // Check for conflicts with the commands that are already running
    for (var state : checkAgainst) {
      if (parentState != null
          && (state.command() == parentState.command() || parentState.hasAncestor(state))) {
        // Can't conflict with an ancestor command
        continue;
      }

      var c = state.command();
      if (c.conflictsWith(command) && maxAncestorPriority < state.effectivePriority()) {
        return c;
      }
    }

    return null;
  }

  private void evictConflictingOnDeckCommands(Command command) {
    for (var iterator = m_queuedToRun.iterator(); iterator.hasNext(); ) {
      var scheduledState = iterator.next();
      var scheduledCommand = scheduledState.command();
      if (scheduledCommand.conflictsWith(command)) {
        // Remove the lower priority conflicting command from the on deck commands.
        // We don't need to call removeOrphanedChildren here because it hasn't started yet,
        // meaning it hasn't had a chance to schedule any children
        iterator.remove();
        emitInterruptedEvent(scheduledCommand, command);
        emitCanceledEvent(scheduledCommand);
      }
    }
  }

  /**
   * Cancels all running commands with which an incoming state conflicts. Ancestor commands of the
   * incoming state will not be canceled.
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  private void evictConflictingRunningCommands(CommandState incomingState) {
    // The set of root states with which the incoming state conflicts but does not inherit from
    Set<CommandState> conflictingRootStates = new HashSet<>();
    for (CommandState state : m_runningCommands.values()) {
      if (!incomingState.command().conflictsWith(state.command())) {
        continue;
      }
      if (state.command() == incomingState.command() || incomingState.hasAncestor(state)) {
        // Ancestors of the incoming state will not be canceled
        continue;
      }

      // Find the highest level ancestor of the conflicting command from which the
      // incoming state does _not_ inherit. If they're totally unrelated, this will
      // get the very root ancestor; otherwise, it'll return a direct sibling of the
      // incoming command
      if (incomingState.root() != state.root()) {
        // Completely separate compositions. Flag the conflicting root state; when we cancel it,
        // all its descendants will be canceled too.
        CommandState rootState = m_runningCommands.get(state.root());
        if (rootState != null) {
          conflictingRootStates.add(rootState);
        }
      } else {
        // They share the same root. Find the highest non-shared ancestor in state's ancestry.
        int commonDepth = 0;
        int minDepth = Math.min(incomingState.depth(), state.depth());
        var incomingAncestors = incomingState.ancestors();
        var stateAncestors = state.ancestors();

        for (int i = 1; i <= minDepth; i++) {
          CommandState incoming =
              (i < incomingState.depth()) ? incomingAncestors[i] : incomingState;
          CommandState stCmd = (i < state.depth()) ? stateAncestors[i] : state;
          if (incoming == stCmd) {
            commonDepth = i;
          } else {
            break;
          }
        }

        int branchDepth = commonDepth + 1;
        if (branchDepth < state.depth()) {
          CommandState branchState = stateAncestors[branchDepth];
          if (branchState != null) {
            conflictingRootStates.add(branchState);
          }
        } else {
          conflictingRootStates.add(state);
        }
      }
    }

    // Cancel the root commands
    for (var conflictingState : conflictingRootStates) {
      emitInterruptedEvent(conflictingState.command(), incomingState.command());
      cancel(conflictingState.command());
    }
  }

  /**
   * Cancels a command and any other command scheduled by it. This occurs immediately and does not
   * need to wait for a call to {@link #run()}. Any command that it scheduled will also be canceled
   * to ensure commands within compositions do not continue to run.
   *
   * <p>This has no effect if the given command is not currently scheduled or running.
   *
   * @param command the command to cancel
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public void cancel(Command command) {
    var currentState = currentState();
    if (currentState != null && command == currentState.command()) {
      currentState.coroutine().requestCancellation(); // yields internally
      return;
    }

    CommandState state = m_runningCommands.remove(command);
    boolean running = state != null;

    // Evict the command. The next call to run() will schedule the default command for all its
    // required mechanisms, unless another command requiring those mechanisms is scheduled between
    // calling cancel() and calling run()
    boolean queued = m_queuedToRun.removeIf(s -> s.command() == command);

    if (running) {
      CommandState parentState = m_runningCommands.get(state.parent());
      if (parentState != null) {
        parentState.removeChild(state);
      }

      // Only run the hooks if the command was running. If it was on deck or not
      // even in the scheduler at the time, then there's nothing to do
      // Always run onExit first, in case cancellation has special behavior that overrides
      // standard exit logic.
      command.onExit();
      command.onCancel();
    }

    if (running || queued) {
      // Emit a cancellation event only if the given command was in the scheduler
      emitCanceledEvent(command);
    }

    // Clean up any orphaned child commands; their lifespan must not exceed the parent's
    removeOrphanedChildren(state);
  }

  /**
   * Updates the command scheduler. This will run operations in the following order:
   *
   * <ol>
   *   <li>Cancel any commands bound to scopes that have gone inactive, such as having been
   *       scheduled in an opmode that's no longer selected on the driverstation
   *   <li>Drop retention for triggers whose creation scopes have gone inactive, such as being
   *       constructed in an opmode that's no longer selected on the driverstation
   *   <li>Cancel any commands that require mechanisms that are not controllable while the robot is
   *       disabled
   *   <li>Run sideloaded functions from {@link #sideload(Consumer)} and {@link
   *       #addPeriodic(Runnable)}
   *   <li>Update trigger bindings to queue and cancel bound commands
   *   <li>Queue default commands for mechanisms that do not have a queued or running command
   *   <li>Promote queued commands to the running set
   *   <li>For every command in the running set, mount and run that command until it calls {@link
   *       Coroutine#yield()} or exits
   * </ol>
   *
   * <p>This method is intended to be called in a periodic loop like {@link
   * TimedRobot#robotPeriodic()}
   */
  public void run() {
    Commandsv3UsageReporting.reportFramework();

    final long startNanos = RobotController.getTime();

    // Cancel any commands with stale binding scopes
    cancelStaleBindings();

    // Unbind any triggers with stale creation scopes.
    // This allows triggers that can never be used again to be garbage collected to reduce
    // memory usage and avoid potential OOMs from poorly written user code.
    unbindStaleTriggers();

    // If the robot is disabled, cancel any commands that require uncontrollable mechanisms
    cancelCommandsThatCannotRunInDisabled();

    // Sideloads may change some state that affects triggers. Run them first.
    runPeriodicSideloads();

    // Poll triggers next to schedule and cancel commands
    m_eventLoop.poll();

    // Schedule default commands for any mechanisms that don't have a running command and didn't
    // have a new command scheduled by a sideload function or a trigger
    scheduleDefaultCommands();

    // Move all scheduled commands to the running set
    promoteScheduledCommands();

    // Run every command in order until they call Coroutine.yield() or exit
    runCommands();

    final long endNanos = RobotController.getTime();
    m_lastRunTimeMs = Milliseconds.convertFrom(endNanos - startNanos, Nanoseconds);
  }

  private void cancelStaleBindings() {
    for (var iterator = m_activeBindings.iterator(); iterator.hasNext(); ) {
      var binding = iterator.next();
      if (binding.scope().active()) {
        continue;
      }
      cancel(binding.command());
      iterator.remove();
    }
  }

  private void unbindStaleTriggers() {
    // Remove strong references to any triggers that have gone stale. This allows triggers to be
    // garbage collected if they're not referenced outside the scope that created them. We don't
    // clear any command bindings or unbind it from the event loop; otherwise, cached triggers
    // would stop being updated until new command bindings are added.
    for (var iterator = m_boundTriggers.iterator(); iterator.hasNext(); ) {
      var trigger = iterator.next();
      if (!trigger.isScopeActive()) {
        iterator.remove();
      }
    }
  }

  private void cancelCommandsThatCannotRunInDisabled() {
    if (RobotStateFetcher.getFetcher().isEnabled()) {
      // Nothing to do if the robot is enabled
      return;
    }

    List<Command> commandsToCancel = new ArrayList<>();

    for (var runningState : m_runningCommands.values()) {
      var command = runningState.command();
      boolean canRun = true;
      for (var mechanism : command.requirements()) {
        if (!mechanism.controllableDuringDisabled()) {
          canRun = false;
          break;
        }
      }

      if (canRun) {
        continue;
      }

      commandsToCancel.add(runningState.root());
    }

    for (var queuedState : m_queuedToRun) {
      var command = queuedState.command();

      boolean canRun = true;
      for (var mechanism : command.requirements()) {
        if (!mechanism.controllableDuringDisabled()) {
          canRun = false;
          break;
        }
      }

      if (canRun) {
        continue;
      }

      commandsToCancel.add(command);
    }

    for (var command : commandsToCancel) {
      cancel(command);
    }
  }

  /**
   * Adds a bound trigger to this scheduler. The trigger will be unbound from the event loop when
   * its creation scope becomes inactive and may be eligible for garbage collection.
   */
  // package-private for Trigger
  void addBoundTrigger(Trigger trigger) {
    m_boundTriggers.add(trigger);
  }

  /**
   * Removes strong retention for a trigger, allowing it to potentially be garbage collected if no
   * other references to it remain.
   */
  // package-private for Trigger
  void removeBoundTrigger(Trigger trigger) {
    m_boundTriggers.remove(trigger);
  }

  private void promoteScheduledCommands() {
    // Clear any commands that conflict with the scheduled set
    for (var queuedState : m_queuedToRun) {
      evictConflictingRunningCommands(queuedState);
    }

    // Move any scheduled commands to the running set
    for (var queuedState : m_queuedToRun) {
      m_runningCommands.put(queuedState.command(), queuedState);
    }

    // Clear the set of on-deck commands,
    // since we just put them all into the set of running commands
    m_queuedToRun.clear();
  }

  private void runPeriodicSideloads() {
    for (var iterator = m_periodicCallbacks.iterator(); iterator.hasNext(); ) {
      PeriodicCallback callback = iterator.next();
      if (!callback.scope().active()) {
        // The callback's enclosing scope exited - remove without running it and move on
        iterator.remove();
        continue;
      }

      // Update periodic callbacks
      Coroutine coroutine = callback.coroutine();
      if (coroutine.inUnmountableState()) {
        // Nothing to do
        continue;
      }

      coroutine.mount();
      try {
        coroutine.runToYieldPoint();
      } finally {
        Continuation.mountContinuation(null);
      }

      if (coroutine.isDone()
          || coroutine.isInterruptRequested()
          || coroutine.isCancellationRequested()) {
        // Callback finished or requested early termination - remove it from the list
        iterator.remove();
      }
    }
  }

  private void runCommands() {
    // TODO: Track command roots and run the commands in each root in reverse order, but run the
    //       roots in insertion order
    // Tick every command that hasn't been completed yet
    // Run in reverse so parent commands can resume in the same loop cycle an awaited child command
    // completes. Otherwise, parents could only resume on the next loop cycle, introducing a delay
    // at every layer of nesting.
    for (var state : List.copyOf(m_runningCommands.values()).reversed()) {
      runCommand(state);
    }
  }

  /**
   * Mounts and runs a command until it yields or exits.
   *
   * @param state The command state to run
   */
  @SuppressWarnings("PMD.AvoidCatchingGenericException")
  private void runCommand(CommandState state) {
    final var command = state.command();
    final var coroutine = state.coroutine();

    if (coroutine.inUnmountableState()) {
      // Nothing to do
      return;
    }

    if (!m_runningCommands.containsKey(command)) {
      // Probably canceled by an owning composition, do not run
      return;
    }

    var previousState = currentState();

    m_currentCommandAncestry.push(state);
    long startNanos = RobotController.getTime();
    emitMountedEvent(command);
    coroutine.mount();
    try {
      coroutine.runToYieldPoint();
    } catch (RuntimeException e) {
      // Command encountered an uncaught exception.
      handleCommandException(state, e);
    } finally {
      long endNanos = RobotController.getTime();
      double elapsedMs = Milliseconds.convertFrom(endNanos - startNanos, Nanoseconds);
      state.setLastRuntimeMs(elapsedMs);

      if (state.equals(currentState())) {
        // Remove the command we just ran from the top of the stack
        m_currentCommandAncestry.pop();
      }

      if (previousState != null) {
        // Remount the parent command, if there is one
        previousState.coroutine().mount();
      } else {
        Continuation.mountContinuation(null);
      }
    }

    if (coroutine.isCancellationRequested()) {
      cancel(command);
    } else if (coroutine.isDone()) {
      handleCommandCompletion(command);
    } else if (coroutine.getForkResult() != null) {
      handleCoroutineIRQ(coroutine.getForkResult(), command);
    } else {
      // Yielded
      emitYieldedEvent(command);
    }
  }

  private void handleCommandCompletion(Command command) {
    command.onExit();
    emitCompletedEvent(command);
    var state = m_runningCommands.remove(command);
    if (state != null) {
      if (state.parent() != null) {
        CommandState parentState = m_runningCommands.get(state.parent());
        if (parentState != null) {
          parentState.removeChild(state);
        }
      }
      removeOrphanedChildren(state);
    }
  }

  private void handleCoroutineIRQ(Coroutine.ForkResult failure, Command command) {
    Command root = getRoot(command); // capture the root command before modifying scheduler state
    emitForkFailureEvent(command, failure.getFailedCommands());
    cancel(root);
  }

  /**
   * Handles uncaught runtime exceptions from a mounted and running command. The command's ancestor
   * and child commands will all be canceled and the exception's backtrace will be modified to
   * include the stack frames of the schedule call site.
   *
   * @param state The state of the command that encountered the exception.
   * @param e The exception that was thrown.
   * @throws RuntimeException rethrows the exception, with a modified backtrace pointing to the
   *     schedule site
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  private void handleCommandException(CommandState state, RuntimeException e) {
    var command = state.command();

    // Fetch the root command
    // (needs to be done before removing the failed command from the running set)
    final Command root = state.root();

    // Remove it from the running set.
    m_runningCommands.remove(command);
    if (state.parent() != null) {
      CommandState parentState = m_runningCommands.get(state.parent());
      if (parentState != null) {
        parentState.removeChild(state);
      }
    }

    // Intercept the exception, inject stack frames from the schedule site, and rethrow it
    var binding = state.binding();
    e.setStackTrace(
        CommandTraceHelper.modifyTrace(
            e.getStackTrace(), binding.stackTraceStore().getStackTrace()));
    emitCompletedWithErrorEvent(command, e);

    // Clean up child commands after emitting the event so child Canceled events are emitted
    // after the parent's CompletedWithError
    removeOrphanedChildren(state);

    // Bubble up to the root and cancel all commands between the root and this one
    // Note: Because we remove the command from the running set above, we still need to
    //       clean up all the failed command's children
    if (root != null && root != command) {
      cancel(root);
    }

    // Then rethrow the exception
    throw e;
  }

  /**
   * Gets the currently executing command state, or null if no command is currently executing.
   *
   * @return the currently executing command state
   */
  private CommandState currentState() {
    if (m_currentCommandAncestry.isEmpty()) {
      // Avoid EmptyStackException
      return null;
    }

    return m_currentCommandAncestry.peek();
  }

  /**
   * Gets the currently executing command, or null if no command is currently executing.
   *
   * @return the currently executing command
   */
  public Command currentCommand() {
    var state = currentState();
    if (state == null) {
      return null;
    }

    return state.command();
  }

  private void scheduleDefaultCommands() {
    m_defaultCommandBindings.keySet().forEach(this::processDefaultCommands);
  }

  private void processDefaultCommands(Mechanism mechanism) {
    var bindings = m_defaultCommandBindings.get(mechanism);

    // Remove default command bindings that are no longer active.
    // If a default command is running when its scope goes inactive, also be sure to cancel it.
    bindings.removeIf(
        b -> {
          if (!b.scope().active()) {
            cancel(b.command());
            return true;
          }
          return false;
        });

    if (bindings.isEmpty()) {
      // Nothing to do. No active bindings remain.
      return;
    }

    // Cancel any default command except the narrowest-scoped one (the last binding in the list)
    for (int i = 0; i < bindings.size() - 1; i++) {
      Command widerScopeDefaultCommand = bindings.get(i).command();
      cancel(widerScopeDefaultCommand);
    }

    if (!RobotStateFetcher.getFetcher().isEnabled() && !mechanism.controllableDuringDisabled()) {
      // Default commands can never be scheduled if the robot is disabled and the mechanism is not
      // controllable during disabled, so there's no point in attempting to queue the default
      // command
      return;
    }

    // Check if the mechanism is currently in use. We can queue the default command if it's not.
    for (Command runningCommand : m_runningCommands.keySet()) {
      if (runningCommand.requires(mechanism)) {
        return;
      }
    }
    for (CommandState queuedState : m_queuedToRun) {
      if (queuedState.command().requires(mechanism)) {
        return;
      }
    }

    // Nothing currently running or queued that needs this mechanism. Queue the default command.
    var defaultCommand = bindings.getLast();
    schedule(defaultCommand);
  }

  /**
   * Removes all commands descended from a parent command. This is used to ensure that any command
   * scheduled within a composition or group cannot live longer than any ancestor.
   *
   * @param parentState the command state whose descendants to remove from the scheduler
   */
  private void removeOrphanedChildren(CommandState parentState) {
    if (parentState == null || parentState.children().isEmpty()) {
      return;
    }
    var currentState = currentState();
    CommandState childContainingCurrentCommand = null;

    var children = List.copyOf(parentState.children());

    // Defer cancellation of the child containing the currently mounted command.
    // This avoids issues where a mounted command canceling its parent (or further ancestor)
    // would get cleaned up, but not its siblings.
    for (CommandState child : children) {
      if (childContainingCurrentCommand == null && containsCurrentCommand(child, currentState)) {
        childContainingCurrentCommand = child;
      } else {
        cancel(child.command());
      }
    }

    if (childContainingCurrentCommand != null) {
      cancel(childContainingCurrentCommand.command());
    }
  }

  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  private boolean containsCurrentCommand(CommandState child, CommandState currentState) {
    if (currentState == null) {
      return false;
    }

    return child.command() == currentState.command() || currentState.hasAncestor(child);
  }

  /**
   * Builds a coroutine object that the command will be bound to. The coroutine will be scoped to
   * this scheduler object and cannot be used by another scheduler instance.
   *
   * @param command the command for which to build a coroutine
   * @return the binding coroutine
   */
  private Coroutine buildCoroutine(Command command) {
    return new Coroutine(this, m_scope, command::run);
  }

  /**
   * Checks if a command is currently running.
   *
   * @param command the command to check
   * @return true if the command is running, false if not
   */
  public boolean isRunning(Command command) {
    return m_runningCommands.containsKey(command);
  }

  /**
   * Checks if a command is currently scheduled to run, but is not yet running.
   *
   * @param command the command to check
   * @return true if the command is scheduled to run, false if not
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public boolean isScheduled(Command command) {
    for (CommandState queued : m_queuedToRun) {
      if (queued.command() == command) {
        return true;
      }
    }

    return false;
  }

  /**
   * Checks if a command is currently scheduled to run, or is already running.
   *
   * @param command the command to check
   * @return true if the command is scheduled to run or is already running, false if not
   */
  public boolean isScheduledOrRunning(Command command) {
    return isScheduled(command) || isRunning(command);
  }

  /**
   * Gets the set of all currently running commands. Commands are returned in the order in which
   * they were scheduled. The returned set is read-only.
   *
   * @return the currently running commands
   */
  public Collection<Command> getRunningCommands() {
    return List.copyOf(m_runningCommands.keySet());
  }

  /**
   * Gets all the currently running commands that require a particular mechanism. Commands are
   * returned in the order in which they were scheduled. The returned list is read-only.
   *
   * @param mechanism the mechanism to get the commands for
   * @return the currently running commands that require the mechanism.
   */
  public List<Command> getRunningCommandsFor(Mechanism mechanism) {
    List<Command> runningCommands = new ArrayList<>();
    m_runningCommands.forEach(
        (command, state) -> {
          if (command.requires(mechanism)) {
            runningCommands.add(command);
          }
        });
    return runningCommands;
  }

  /**
   * Cancels all currently running and scheduled commands. All default commands will be scheduled on
   * the next call to {@link #run()}, unless a higher priority command is scheduled or triggered
   * after {@code cancelAll()} is used.
   */
  public void cancelAll() {
    for (var onDeckIter = m_queuedToRun.iterator(); onDeckIter.hasNext(); ) {
      var state = onDeckIter.next();
      onDeckIter.remove();
      emitCanceledEvent(state.command());
    }

    for (var liveIter = m_runningCommands.entrySet().iterator(); liveIter.hasNext(); ) {
      var entry = liveIter.next();
      liveIter.remove();
      Command canceledCommand = entry.getKey();
      // Always run onExit first, in case cancellation has special behavior that overrides
      // standard exit logic.
      canceledCommand.onExit();
      canceledCommand.onCancel();
      emitCanceledEvent(canceledCommand);
    }
  }

  /**
   * An event loop used by the scheduler to poll triggers that schedule or cancel commands. This
   * event loop is always polled on every call to {@link #run()}. Custom event loops need to be
   * bound to this one for synchronicity with the scheduler; however, they can always be polled
   * manually before or after the call to {@link #run()}.
   *
   * @return the default event loop.
   */
  @NoDiscard
  public EventLoop getDefaultEventLoop() {
    return m_eventLoop;
  }

  /**
   * For internal use.
   *
   * @return The commands that have been scheduled but not yet started.
   */
  @NoDiscard
  public Collection<Command> getQueuedCommands() {
    List<Command> queuedCommands = new ArrayList<>();
    m_queuedToRun.forEach(state -> queuedCommands.add(state.command()));
    return queuedCommands;
  }

  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  private Command getRoot(Command command) {
    var state = m_runningCommands.get(command);
    if (state != null) {
      return state.root();
    }
    for (var queued : m_queuedToRun) {
      if (queued.command() == command) {
        return queued.root();
      }
    }
    return command;
  }

  /**
   * For internal use.
   *
   * @param command The command to check
   * @return The command that forked the provided command. Null if the command is not a child of
   *     another command.
   */
  public Command getParentOf(Command command) {
    var state = m_runningCommands.get(command);
    if (state == null) {
      return null;
    }
    return state.parent();
  }

  /**
   * Gets how long a command took to run in the previous cycle. If the command is not currently
   * running, returns -1.
   *
   * @param command The command to check
   * @return How long, in milliseconds, the command last took to execute.
   */
  public double lastCommandRuntimeMs(Command command) {
    if (m_runningCommands.containsKey(command)) {
      return m_runningCommands.get(command).lastRuntimeMs();
    } else {
      return -1;
    }
  }

  /**
   * Gets how long a command has taken to run, in aggregate, since it was most recently scheduled.
   * If the command is not currently running, returns -1.
   *
   * @param command The command to check
   * @return How long, in milliseconds, the command has taken to execute in total
   */
  public double totalRuntimeMs(Command command) {
    if (m_runningCommands.containsKey(command)) {
      return m_runningCommands.get(command).totalRuntimeMs();
    } else {
      // Not running; no data
      return -1;
    }
  }

  /**
   * Gets the unique run id for a scheduled or running command. If the command is not currently
   * scheduled or running, this function returns {@code 0}.
   *
   * @param command The command to get the run ID for
   * @return The run ID of the command
   */
  @NoDiscard
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public int runId(Command command) {
    if (m_runningCommands.containsKey(command)) {
      return m_runningCommands.get(command).id();
    }

    // Check scheduled commands
    for (var scheduled : m_queuedToRun) {
      if (scheduled.command() == command) {
        return scheduled.id();
      }
    }

    return 0;
  }

  /**
   * Gets how long the scheduler took to process its most recent {@link #run()} invocation, in
   * milliseconds. Defaults to -1 if the scheduler has not yet run.
   *
   * @return How long, in milliseconds, the scheduler last took to execute.
   */
  @NoDiscard
  public double lastRuntimeMs() {
    return m_lastRunTimeMs;
  }

  // Event-base telemetry and helpers. The static factories are for convenience to automatically
  // set the timestamp instead of littering RobotController.getTime() everywhere.

  private void emitScheduledEvent(Command command) {
    var event = new SchedulerEvent.Scheduled(command, RobotController.getTime());
    emitEvent(event);
  }

  private void emitMountedEvent(Command command) {
    var event = new SchedulerEvent.Mounted(command, RobotController.getTime());
    emitEvent(event);
  }

  private void emitYieldedEvent(Command command) {
    var event = new SchedulerEvent.Yielded(command, RobotController.getTime());
    emitEvent(event);
  }

  private void emitCompletedEvent(Command command) {
    var event = new SchedulerEvent.Completed(command, RobotController.getTime());
    emitEvent(event);
  }

  private void emitCompletedWithErrorEvent(Command command, Throwable error) {
    var event = new SchedulerEvent.CompletedWithError(command, error, RobotController.getTime());
    emitEvent(event);
  }

  private void emitCanceledEvent(Command command) {
    var event = new SchedulerEvent.Canceled(command, RobotController.getTime());
    emitEvent(event);
  }

  private void emitInterruptedEvent(Command command, Command interrupter) {
    var event = new SchedulerEvent.Interrupted(command, interrupter, RobotController.getTime());
    emitEvent(event);
  }

  private void emitForkFailureEvent(Command command, List<ScheduleResult.Failure> failures) {
    var event = new SchedulerEvent.ForkFailure(command, failures, RobotController.getTime());
    emitEvent(event);
  }

  /**
   * Adds a listener to handle events that are emitted by the scheduler. Events are emitted when
   * certain actions are taken by user code or by internal processing logic in the scheduler.
   * Listeners should take care to be quick, simple, and not schedule or cancel commands, as that
   * may cause inconsistent scheduler behavior or even cause a program crash.
   *
   * <p>Listeners are primarily expected to be for data logging and telemetry. In particular, a
   * one-shot command (one that never calls {@link Coroutine#yield()}) will never appear in the
   * standard protobuf telemetry because it is scheduled, runs, and finishes all in a single
   * scheduler cycle. However, {@link SchedulerEvent.Scheduled},{@link SchedulerEvent.Mounted}, and
   * {@link SchedulerEvent.Completed} events will be emitted corresponding to those actions, and
   * user code can listen for and log such events.
   *
   * @param listener The listener to add. Cannot be null.
   * @throws NullPointerException if given a null listener
   */
  public void addEventListener(Consumer<? super SchedulerEvent> listener) {
    ErrorMessages.requireNonNullParam(listener, "listener", "addEventListener");

    reportUsage(Commandsv3UsageReporting.SCHEDULER_EVENT_LISTENER);

    m_eventListeners.add(listener);
  }

  private void emitEvent(SchedulerEvent event) {
    // TODO: Prevent listeners from interacting with the scheduler.
    //       Scheduling or canceling commands while the scheduler is processing will probably cause
    //       bugs in user code or even a program crash.
    for (var listener : m_eventListeners) {
      listener.accept(event);
    }
  }
}
