// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import org.wpilib.framework.OpModeRobot;
import org.wpilib.hardware.hal.RobotMode;
import org.wpilib.opmode.OpMode;
import org.wpilib.util.Color;

/**
 * An {@link OpModeRobot} that ties opmode-scoped command bindings to the lifetime of each opmode
 * instance. Trigger bindings created while an opmode is selected (for example, in the opmode's
 * constructor) are removed, and their commands canceled, when that opmode instance is closed. This
 * prevents bindings from being duplicated when the same opmode is run multiple times, such as
 * across repeated enable/disable cycles.
 *
 * <p>The {@link Scheduler#getDefault() default scheduler} is notified automatically by {@link
 * OpModeRobot}. If a different scheduler is passed to the constructor, that scheduler is also
 * notified of opmode closes; bindings on any other independent scheduler keep the default behavior
 * of staying active for as long as the opmode is selected.
 *
 * <p>Bindings created inside an opmode's {@link org.wpilib.opmode.OpMode#close()} method are not
 * cleaned up with that opmode, since listeners are notified before {@code close()} runs.
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
public abstract class CommandOpModeRobot extends OpModeRobot {
  private final Scheduler m_scheduler;

  /**
   * Creates a robot using the {@link Scheduler#getDefault() default scheduler} and the default loop
   * period.
   */
  public CommandOpModeRobot() {
    this(Scheduler.getDefault());
  }

  /**
   * Creates a robot using the given scheduler and the default loop period.
   *
   * @param scheduler The scheduler whose opmode-scoped bindings should be cleaned up when opmodes
   *     are closed.
   */
  public CommandOpModeRobot(Scheduler scheduler) {
    this(scheduler, DEFAULT_PERIOD);
  }

  /**
   * Creates a robot using the given scheduler and loop period.
   *
   * @param scheduler The scheduler whose opmode-scoped bindings should be cleaned up when opmodes
   *     are closed.
   * @param period The loop period in seconds.
   */
  @SuppressWarnings({"this-escape", "PMD.CompareObjectsWithEquals"})
  public CommandOpModeRobot(Scheduler scheduler, double period) {
    super(period);
    m_scheduler = requireNonNullParam(scheduler, "scheduler", "CommandOpModeRobot");
    // OpModeRobot already notifies Scheduler.getDefault() on opmode close.
    if (scheduler != Scheduler.getDefault()) {
      addOpModeCloseListener((_, _) -> scheduler.incrementOpModeGeneration());
    }
  }

  /**
   * An opmode that schedules a single command when it starts. Created by the {@code addOpMode}
   * overloads that accept a {@link Command}.
   *
   * <p>The command is scheduled while the opmode is selected, so it is scoped to this opmode
   * instance and is canceled on the scheduler's next run after the opmode is closed.
   *
   * @param scheduler The scheduler to schedule the command on.
   * @param command The command to schedule when the opmode starts.
   */
  // package-private for testing
  record CommandOpMode(Scheduler scheduler, Command command) implements OpMode {
    @Override
    public void start() {
      scheduler.schedule(command);
    }
  }

  /**
   * Adds an opmode that schedules a single command when it starts. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * <p>The command is scheduled on this robot's scheduler and is scoped to the opmode. If it is
   * still running when the opmode is closed, it is canceled on the scheduler's next run.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param textColor text color, or null for default
   * @param backgroundColor background color, or null for default
   * @param command the command to schedule when the opmode starts
   */
  public void addOpMode(
      RobotMode mode,
      String name,
      String group,
      String description,
      Color textColor,
      Color backgroundColor,
      Command command) {
    requireNonNullParam(command, "command", "addOpMode");
    addOpMode(
        mode,
        name,
        group,
        description,
        textColor,
        backgroundColor,
        () -> new CommandOpMode(m_scheduler, command));
  }

  /**
   * Adds an opmode that schedules a single command when it starts. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * <p>The command is scheduled on this robot's scheduler and is scoped to the opmode. If it is
   * still running when the opmode is closed, it is canceled on the scheduler's next run.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param description description of the operating mode
   * @param command the command to schedule when the opmode starts
   */
  public void addOpMode(
      RobotMode mode, String name, String group, String description, Command command) {
    addOpMode(mode, name, group, description, null, null, command);
  }

  /**
   * Adds an opmode that schedules a single command when it starts. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * <p>The command is scheduled on this robot's scheduler and is scoped to the opmode. If it is
   * still running when the opmode is closed, it is canceled on the scheduler's next run.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param group group of the operating mode
   * @param command the command to schedule when the opmode starts
   */
  public void addOpMode(RobotMode mode, String name, String group, Command command) {
    addOpMode(mode, name, group, "", command);
  }

  /**
   * Adds an opmode that schedules a single command when it starts. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * <p>The command is scheduled on this robot's scheduler and is scoped to the opmode. If it is
   * still running when the opmode is closed, it is canceled on the scheduler's next run.
   *
   * @param mode robot mode
   * @param name name of the operating mode
   * @param command the command to schedule when the opmode starts
   */
  public void addOpMode(RobotMode mode, String name, Command command) {
    addOpMode(mode, name, "", command);
  }

  /**
   * Adds an opmode that schedules a single command when it starts. It's necessary to call
   * publishOpModes() to make the added mode visible to the driver station.
   *
   * <p>The command is scheduled on this robot's scheduler and is scoped to the opmode. If it is
   * still running when the opmode is closed, it is canceled on the scheduler's next run.
   *
   * @param mode robot mode
   * @param command the command to schedule when the opmode starts
   */
  public void addOpMode(RobotMode mode, Command command) {
    addOpMode(mode, command.name(), command);
  }
}
