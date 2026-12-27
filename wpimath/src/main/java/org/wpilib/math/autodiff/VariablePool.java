// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.math.autodiff;

import java.util.ArrayDeque;
import java.util.Deque;
import org.wpilib.util.ErrorMessages;
import org.wpilib.util.cleanup.CleanupPool;

/**
 * Cleans up implicitly allocated Variables via try-with-resources.
 *
 * <p>This implements a per-thread stack of Variable pools. The user can create pools via
 * try-with-resources. Variable and VariableMatrix instances will register themselves with the
 * latest pool on the current thread. Variables created outside a pool aren't cleaned up
 * automatically.
 *
 * <p>It's strongly recommended to only instantiate this class via try-with-resources so the close()
 * methods are always called in the correct order (i.e., nested scopes).
 */
public class VariablePool implements AutoCloseable {
  private static final ThreadLocal<Deque<VariablePool>> s_variablePoolStack =
      ThreadLocal.withInitial(ArrayDeque::new);

  // Cleans up Variables in the scope of this VariablePool
  private final CleanupPool m_cleanupPool = new CleanupPool();

  /** Default constructor. */
  @SuppressWarnings("this-escape")
  public VariablePool() {
    s_variablePoolStack.get().addFirst(this);
  }

  @Override
  public void close() {
    m_cleanupPool.close();
    s_variablePoolStack.get().removeFirst();
  }

  /**
   * Registers a Variable with the current thread's latest pool for cleanup, if one exists.
   *
   * @param variable The Variable to register
   * @return The registered Variable
   */
  public static Variable register(Variable variable) {
    ErrorMessages.requireNonNullParam(variable, "variable", "register");
    var pool = s_variablePoolStack.get().peekFirst();
    if (pool != null) {
      pool.m_cleanupPool.register(variable);
    }
    return variable;
  }
}
