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
 * <p>Each thread has its own stack of Variable pools, which the user creates via
 * try-with-resources. Variable and VariableMatrix instances will register themselves with the
 * latest pool on the current thread. If no pool is open on the current thread, they aren't
 * registered, and the caller must close them.
 *
 * <p>Because the stacks are per thread, separate threads can build and solve separate problems
 * concurrently. A VariablePool must be closed on the thread that created it, and Variables must not
 * be shared between threads.
 *
 * <p>It's strongly recommended to only instantiate this class via try-with-resources so the close()
 * methods are always called in the correct order (i.e., nested scopes).
 */
public class VariablePool implements AutoCloseable {
  // Each thread has its own pool stack
  private static final ThreadLocal<Deque<VariablePool>> s_variablePoolStack =
      ThreadLocal.withInitial(ArrayDeque::new);

  // The thread that created this VariablePool
  private final Thread m_thread = Thread.currentThread();

  // Cleans up Variables in the scope of this VariablePool
  private final CleanupPool m_cleanupPool = new CleanupPool();

  /** Default constructor. */
  @SuppressWarnings("this-escape")
  public VariablePool() {
    s_variablePoolStack.get().addFirst(this);
  }

  /**
   * Cleans up the Variables registered with this pool.
   *
   * @throws IllegalStateException if called from a different thread than the one that created this
   *     pool, if this pool was already closed, or if this isn't the most recently created open pool
   *     on this thread.
   */
  @Override
  @SuppressWarnings("PMD.CompareObjectsWithEquals")
  public void close() {
    if (Thread.currentThread() != m_thread) {
      throw new IllegalStateException("VariablePool must be closed on the thread that created it");
    }
    var stack = s_variablePoolStack.get();
    if (stack.peekFirst() != this) {
      if (stack.contains(this)) {
        throw new IllegalStateException(
            "VariablePools must be closed in reverse order of creation");
      }
      throw new IllegalStateException("VariablePool was already closed");
    }
    m_cleanupPool.close();
    stack.removeFirst();
  }

  /**
   * Registers a Variable with the latest pool on the current thread for cleanup. If no pool is open
   * on the current thread, the Variable isn't registered, and the caller must close it.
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
