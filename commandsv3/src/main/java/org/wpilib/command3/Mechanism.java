// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.wpilib.command3.internal.Commandsv3UsageReporting.MECHANISM_IDLE_FOR_DURATION;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.MECHANISM_IDLE_UNTIL;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.MECHANISM_RUN;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.MECHANISM_RUN_REPEATEDLY;
import static org.wpilib.command3.internal.Commandsv3UsageReporting.reportUsage;

import java.util.List;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import org.wpilib.annotation.NoDiscard;
import org.wpilib.units.measure.Time;

/**
 * Generic interface to represent mechanisms on a robot. Commands can require sole ownership of a
 * mechanism; when a command that requires a mechanism is running, no other commands may use it at
 * the same time.
 *
 * <p>Even though this interface is named "Mechanism", it may be used to represent other physical
 * hardware on a robot that should be controlled with commands - for example, an LED strip or a
 * vision processor that can switch between different pipelines could be represented as mechanisms.
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
public interface Mechanism {
  /**
   * Returns the scheduler under which this subsystem and its default commands are registered. The
   * scheduler is also used to fetch running commands for the subsystem.
   *
   * @return The registered scheduler.
   */
  default Scheduler getRegisteredScheduler() {
    return Scheduler.getDefault();
  }

  /**
   * Marks this mechanism as being controllable when the robot is in a disabled mode. If a mechanism
   * is not controllable, commands that require it cannot be scheduled when the robot is disabled
   * and will be canceled when the robot enters a disabled mode.
   *
   * <p>By default, mechanisms are not controllable during disabled. Override this method to return
   * {@code true} if the mechanism should be controllable during disabled modes.
   *
   * @return Whether this mechanism is controllable during disabled modes.
   */
  default boolean controllableDuringDisabled() {
    return false;
  }

  /**
   * Gets the name of this mechanism. This will default to the name of this mechanism's class.
   *
   * @return The name of the mechanism.
   */
  @NoDiscard
  default String getName() {
    return getClass().getSimpleName();
  }

  /**
   * Sets the default command to run on the mechanism when no other command is scheduled. The
   * default command's priority is effectively the minimum allowable priority for any command
   * requiring a mechanism. For this reason, it's recommended that a default command have a priority
   * less than {@link Command#DEFAULT_PRIORITY} so it doesn't prevent low-priority commands from
   * running.
   *
   * <p>The default command is initially an idle command that only owns the mechanism without doing
   * anything. This command has the lowest possible priority to allow any other command to run.
   *
   * @param defaultCommand the new default command
   */
  default void setDefaultCommand(Command defaultCommand) {
    getRegisteredScheduler().setDefaultCommand(this, defaultCommand);
  }

  /**
   * Gets the default command that was set by the latest call to {@link
   * #setDefaultCommand(Command)}.
   *
   * @return The currently configured default command
   */
  default Command getDefaultCommand() {
    return getRegisteredScheduler().getDefaultCommandFor(this);
  }

  /**
   * Starts building a command that requires this mechanism.
   *
   * @param commandBody The main function body of the command.
   * @return The command builder, for further configuration.
   */
  default NeedsNameBuilderStage run(Consumer<Coroutine> commandBody) {
    reportUsage(MECHANISM_RUN);

    // Bypasses `Command.requiring` so we don't incidentally report usage by an internal function
    return new StagedCommandBuilder().requiring(this).executing(commandBody);
  }

  /**
   * Starts building a command that requires this mechanism. The given function will be called
   * repeatedly in an infinite loop. Useful for building commands that don't need state or multiple
   * stages of logic.
   *
   * @param loopBody The body of the infinite loop.
   * @return The command builder, for further configuration.
   */
  default NeedsNameBuilderStage runRepeatedly(Runnable loopBody) {
    reportUsage(MECHANISM_RUN_REPEATEDLY);

    // Bypasses `Command.requiring` so we don't incidentally report usage by an internal function
    return new StagedCommandBuilder()
        .requiring(this)
        .executing(
            coroutine -> {
              while (true) {
                loopBody.run();
                coroutine.yield();
              }
            });
  }

  /**
   * Returns a command that idles this mechanism until another command claims it. The idle command
   * has {@link Command#LOWEST_PRIORITY the lowest priority} and can be interrupted by any other
   * command.
   *
   * <p>The {@link #getDefaultCommand() default command} for every mechanism is an idle command
   * unless a different default command has been configured.
   *
   * @return A new idle command.
   */
  default Command idle() {
    return run(Coroutine::park).withPriority(Command.LOWEST_PRIORITY).named(getName() + "[IDLE]");
  }

  /**
   * Returns a command that idles this mechanism for the given duration of time.
   *
   * @param duration How long the mechanism should idle for.
   * @return A new idle command.
   */
  default Command idleFor(Time duration) {
    reportUsage(MECHANISM_IDLE_FOR_DURATION);

    return idle().withTimeout(duration);
  }

  /**
   * Returns a command that idles this mechanism until the given condition becomes true.
   *
   * @param condition What condition the mechanism should wait for.
   * @return A new idle command.
   */
  default Command idleUntil(BooleanSupplier condition) {
    reportUsage(MECHANISM_IDLE_UNTIL);

    return idle().until(condition).withAutomaticName();
  }

  /**
   * Gets all running commands that require this mechanism. Commands are returned in the order in
   * which they were scheduled. The returned list is read-only. Every command in the list will have
   * been scheduled by the previous entry in the list or by intermediate commands that do not
   * require the mechanism.
   *
   * @return The currently running commands that require the mechanism.
   */
  @NoDiscard
  default List<Command> getRunningCommands() {
    return getRegisteredScheduler().getRunningCommandsFor(this);
  }
}
