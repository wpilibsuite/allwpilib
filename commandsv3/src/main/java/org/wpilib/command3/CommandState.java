// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static java.util.Objects.requireNonNull;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * Represents the state of a command as it is executed by the scheduler. This includes the command
 * itself, but also holds the {@link Coroutine} issued to back it, its full ancestry, effective
 * priority, and the {@link Binding} that triggered it.
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
final class CommandState {
  private static final CommandState[] EMPTY_ANCESTORS = new CommandState[0];

  // Two billion unique IDs should be enough for anybody.
  private static int s_lastId = 0;

  private final Command m_command;
  private final CommandState m_parent;
  private final CommandState m_root;
  /** How deep the command is within its composition; or, how many ancestors it has. */
  private final int m_depth;
  /**
   * The ancestors of the command, in order from root to direct parent.
   */
  private final CommandState[] m_ancestors;
  private final List<CommandState> m_children = new ArrayList<>();

  private final Coroutine m_coroutine;
  private final Binding m_binding;
  private double m_lastRuntimeMs = -1;
  private double m_totalRuntimeMs;
  private final int m_id;

  /**
   * Creates a new command state object.
   *
   * @param command The command being tracked.
   * @param parentState The state of the parent command composition that scheduled the tracked
   *     command. Null if the command was scheduled by a top level construct like trigger bindings
   *     or manually scheduled by a user.
   * @param coroutine The coroutine to which the command is bound.
   * @param binding The binding that caused the command to be scheduled.
   */
  CommandState(Command command, CommandState parentState, Coroutine coroutine, Binding binding) {
    m_command = requireNonNull(command, "WPILib bug: command state given null command");
    m_coroutine = requireNonNull(coroutine, "WPILib bug: command state given null coroutine");
    m_binding = requireNonNull(binding, "WPILib bug: command state given null binding");

    if (parentState != null) {
      m_parent = parentState;
      m_root = parentState.rootState();
      m_depth = parentState.depth() + 1;
      m_ancestors = Arrays.copyOf(parentState.ancestors(), m_depth);
      m_ancestors[m_depth - 1] = parentState;
      parentState.addChild(this);
    } else {
      m_parent = null;
      m_root = this;
      m_depth = 0;
      m_ancestors = EMPTY_ANCESTORS;
    }

    // This is incredibly non-thread safe, but nobody should be using the command framework across
    // multiple threads anyway. Worst case scenario, we'll get duplicate IDs for commands scheduled
    // by different threads and cause bad telemetry data without affecting program correctness.
    m_id = ++s_lastId;
  }

  public Command command() {
    return m_command;
  }

  public Command parent() {
    if (m_parent != null) {
      return m_parent.command();
    }
    return null;
  }

  public CommandState parentState() {
    return m_parent;
  }

  /**
   * Gets the root command of the composition this command is part of, or null if the command does
   * not have a parent.
   *
   * @return The composition root, or null if the command does not have a parent.
   */
  public CommandState rootState() {
    return m_root;
  }

  public Command root() {
    if (m_root != null) {
      return m_root.command();
    }
    return null;
  }

  /**
   * Gets the depth of this command in its composition. A value of {@code 0} means the command does
   * not have a parent.
   *
   * @return The depth of this command in its composition.
   */
  public int depth() {
    return m_depth;
  }

  /**
   * Gets the effective priority of the command, which is equal to {@code
   * max(command().priority(), parent().effectivePriority())}.
   *
   * @return The effective priority of the command.
   */
  public int effectivePriority() {
    if (m_parent == null) {
      return m_command.priority();
    } else {
      return Math.max(m_command.priority(), m_parent.effectivePriority());
    }
  }

  /**
   * Gets the ancestors of this command, starting from the root and ending with the parent.
   *
   * <p><strong>Do not modify this array</strong>. For performance reasons, this array is not copied
   * when it is returned.
   *
   * @return An array of ancestors, or an empty array if the command does not have a parent.
   */
  @SuppressWarnings("PMD.MethodReturnsInternalArray")
  public CommandState[] ancestors() {
    return m_ancestors;
  }

  /**
   * Checks if the given command state is a direct ancestor of this one.
   *
   * @param state The command state to check.
   * @return True if the given command state is a direct ancestor of this one, false otherwise.
   */
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public boolean hasAncestor(CommandState state) {
    // O(1) lookup
    int d = state.depth();
    return d < m_depth && m_ancestors[d] == state;
  }

  /**
   * Gets the children of this command state.
   *
   * <p><strong>Do not modify this list</strong>. For performance reasons, this list is not copied
   * when it is returned. If you need to modify the list, use {@link #addChild(CommandState)} and
   * {@link #removeChild(CommandState)}.
   *
   * @return A list of child command states.
   */
  public List<CommandState> children() {
    return m_children;
  }

  /**
   * Adds a child command to this one.
   *
   * @param child The child command state to add.
   */
  public void addChild(CommandState child) {
    m_children.add(child);
  }

  /**
   * Removes a child command from this one.
   *
   * @param child The child command state to remove.
   */
  public void removeChild(CommandState child) {
    m_children.remove(child);
  }

  public Coroutine coroutine() {
    return m_coroutine;
  }

  public Binding binding() {
    return m_binding;
  }

  /**
   * How long the command took to run the last time it executed. Defaults to -1 if the command has
   * not run at least once.
   *
   * @return The runtime, in milliseconds.
   */
  public double lastRuntimeMs() {
    return m_lastRuntimeMs;
  }

  public void setLastRuntimeMs(double lastRuntimeMs) {
    m_lastRuntimeMs = lastRuntimeMs;
    m_totalRuntimeMs += lastRuntimeMs;
  }

  public double totalRuntimeMs() {
    return m_totalRuntimeMs;
  }

  public int id() {
    return m_id;
  }

  @Override
  public boolean equals(Object obj) {
    return obj instanceof CommandState that && m_id == that.m_id;
  }

  @Override
  public int hashCode() {
    return m_id;
  }

  @Override
  public String toString() {
    return "CommandState[command=%s, parent=%s, coroutine=%s, id=%d]"
        .formatted(m_command, m_parent, m_coroutine, m_id);
  }
}
