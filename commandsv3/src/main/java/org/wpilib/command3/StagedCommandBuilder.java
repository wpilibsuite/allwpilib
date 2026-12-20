// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.wpilib.util.ErrorMessages.requireNonNullParam;

import java.util.Arrays;
import java.util.Collection;
import java.util.HashSet;
import java.util.Objects;
import java.util.Set;
import java.util.function.BooleanSupplier;
import java.util.function.Consumer;
import org.wpilib.annotation.NoDiscard;
import org.wpilib.command3.internal.Commandsv3UsageReporting;

/**
 * A builder class for commands. Command configuration is done in stages, where later stages have
 * different configuration options than earlier stages. Commands may only be created after going
 * through every stage, enforcing the presence of required options. All commands <i>must</i> have a
 * set of requirements (which may be empty), a name, and an implementation. The builder stages are
 * defined such that the final stage that creates a command can only be reached after going through
 * the earlier stages to configure those required options.
 *
 * <p>Example usage:
 *
 * <pre>{@code
 * StagedCommandBuilder start = new StagedCommandBuilder();
 * NeedsExecutionBuilderStage withRequirements = start.requiring(mechanism1, mechanism2);
 * NeedsNameBuilderStage withExecution = withRequirements.executing(coroutine -> ...);
 * Command exampleCommand = withExecution.named("Example Command");
 * }</pre>
 *
 * <p>Because every method on the builders returns a builder object, these calls can be chained to
 * cut down on verbosity and make the code easier to read. This is the recommended style:
 *
 * <pre>{@code
 * Command exampleCommand =
 *   new StagedCommandBuilder()
 *     .requiring(mechanism1, mechanism2)
 *     .executing(coroutine -> ...)
 *     .named("Example Command");
 * }</pre>
 *
 * <p>And can be cut down even further by using helper methods provided by the library:
 *
 * <pre>{@code
 * Command exampleCommand =
 *   Command
 *     .requiring(mechanism1, mechanism2)
 *     .executing(coroutine -> ...)
 *     .named("Example Command");
 * }</pre>
 *
 * <p>This class is provided by the Commands v3 VendorDep
 */
@NoDiscard
public final class StagedCommandBuilder {
  private final Set<Mechanism> m_requirements = new HashSet<>();
  private Consumer<Coroutine> m_impl;
  private Runnable m_onCancel = () -> {};
  private Runnable m_onExit = () -> {};
  private String m_name;
  private int m_priority = Command.DEFAULT_PRIORITY;
  private BooleanSupplier m_endCondition;

  private Command m_builtCommand;

  // Using internal anonymous classes to implement the staged builder APIs, but all backed by the
  // state of the enclosing StagedCommandBuilder object

  private final NeedsExecutionBuilderStage m_needsExecutionView =
      new NeedsExecutionBuilderStage() {
        @Override
        public NeedsExecutionBuilderStage requiring(Mechanism requirement) {
          throwIfAlreadyBuilt();

          requireNonNullParam(requirement, "requirement", "StagedCommandBuilder.requiring");
          m_requirements.add(requirement);
          return this;
        }

        @Override
        public NeedsExecutionBuilderStage requiring(Mechanism requirement, Mechanism... extra) {
          throwIfAlreadyBuilt();

          requireNonNullParam(requirement, "requirement", "StagedCommandBuilder.requiring");
          requireNonNullParam(extra, "extra", "StagedCommandBuilder.requiring");

          for (int i = 0; i < extra.length; i++) {
            requireNonNullParam(extra[i], "extra[" + i + "]", "StagedCommandBuilder.requiring");
          }

          m_requirements.add(requirement);
          m_requirements.addAll(Arrays.asList(extra));
          return this;
        }

        @Override
        public NeedsExecutionBuilderStage requiring(Collection<Mechanism> requirements) {
          throwIfAlreadyBuilt();

          requireNonNullParam(requirements, "requirements", "StagedCommandBuilder.requiring");
          int i = 0;
          for (Mechanism requirement : requirements) {
            requireNonNullParam(
                requirement, "requirements[" + i + "]", "StagedCommandBuilder.requiring");
            i++;
          }

          m_requirements.addAll(requirements);
          return this;
        }

        @Override
        public NeedsNameBuilderStage executing(Consumer<Coroutine> impl) {
          throwIfAlreadyBuilt();

          requireNonNullParam(impl, "impl", "StagedCommandBuilder.executing");
          m_impl = impl;
          return m_needsNameView;
        }
      };

  private final NeedsNameBuilderStage m_needsNameView =
      new NeedsNameBuilderStage() {
        @Override
        public NeedsNameBuilderStage whenCanceled(Runnable onCancel) {
          throwIfAlreadyBuilt();

          Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.COMMAND_ON_CANCEL);

          m_onCancel = onCancel;
          return this;
        }

        @Override
        public NeedsNameBuilderStage whenExited(Runnable onExit) {
          throwIfAlreadyBuilt();

          Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.COMMAND_ON_EXIT);

          m_onExit = onExit;
          return this;
        }

        @Override
        public NeedsNameBuilderStage withPriority(int priority) {
          throwIfAlreadyBuilt();

          Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.COMMAND_PRIORITY);

          m_priority = priority;
          return this;
        }

        @Override
        public NeedsNameBuilderStage until(BooleanSupplier endCondition) {
          throwIfAlreadyBuilt();

          Commandsv3UsageReporting.reportUsage(Commandsv3UsageReporting.COMMAND_END_CONDITION);

          m_endCondition = endCondition; // allowed to be null
          return this;
        }

        @Override
        public Command named(String name) {
          throwIfAlreadyBuilt();

          requireNonNullParam(name, "name", "StagedCommandBuilder.withName");
          m_name = name;

          var command = new BuilderBackedCommand(StagedCommandBuilder.this);

          if (m_endCondition == null) {
            // No custom end condition, just return the raw command
            m_builtCommand = command;
          } else {
            // A custom end condition is implemented as a race group, since we cannot modify the
            // command body to inject the end condition.
            m_builtCommand =
                new ParallelGroupBuilder().requiring(command).until(m_endCondition).named(m_name);
          }

          return m_builtCommand;
        }
      };

  private static final class BuilderBackedCommand implements Command {
    private static final Runnable NO_OP = () -> {};

    private final Set<Mechanism> m_requirements;
    private final Consumer<Coroutine> m_impl;
    private final Runnable m_onCancel;
    private final Runnable m_onExit;
    private final String m_name;
    private final int m_priority;

    private BuilderBackedCommand(StagedCommandBuilder builder) {
      // Copy builder fields into the command so the builder object can be garbage collected
      m_requirements = new HashSet<>(builder.m_requirements);
      m_impl = builder.m_impl;
      m_onCancel = Objects.requireNonNullElse(builder.m_onCancel, NO_OP);
      m_onExit = Objects.requireNonNullElse(builder.m_onExit, NO_OP);
      m_name = builder.m_name;
      m_priority = builder.m_priority;
    }

    @Override
    public void run(Coroutine coroutine) {
      m_impl.accept(coroutine);
    }

    @Override
    public void onCancel() {
      m_onCancel.run();
    }

    @Override
    public void onExit() {
      m_onExit.run();
    }

    @Override
    public String name() {
      return m_name;
    }

    @Override
    public Set<Mechanism> requirements() {
      return m_requirements;
    }

    @Override
    public int priority() {
      return m_priority;
    }

    @Override
    public String toString() {
      return name();
    }
  }

  /**
   * Creates a new command builder. All required options must be set on each stage before a command
   * is able to be created. Attempting to create a command without setting all required options will
   * result in a compilation error.
   */
  public StagedCommandBuilder() {}

  /**
   * Explicitly marks the command as requiring no mechanisms. Unless overridden later with {@link
   * NeedsExecutionBuilderStage#requiring(Mechanism)} or a similar method, the built command will
   * not have ownership over any mechanisms when it runs. Use this for commands that don't need to
   * own a mechanism, such as a gyro zeroing command, that does some kind of cleanup task without
   * needing to control something.
   *
   * @return A builder object that can be used to further configure the command.
   */
  public NeedsExecutionBuilderStage noRequirements() {
    throwIfAlreadyBuilt();

    return m_needsExecutionView;
  }

  /**
   * Marks the command as requiring one or more mechanisms. If only a single mechanism is required,
   * prefer a factory function like {@link Mechanism#run(Consumer)} or similar - it will
   * automatically require the mechanism, instead of it needing to be explicitly specified.
   *
   * @param requirement The first required mechanism. Cannot be null.
   * @param extra Any optional extra required mechanisms. May be empty, but cannot be null or
   *     contain null values.
   * @return A builder object that can be used to further configure the command.
   */
  public NeedsExecutionBuilderStage requiring(Mechanism requirement, Mechanism... extra) {
    throwIfAlreadyBuilt();

    requireNonNullParam(requirement, "requirement", "StagedCommandBuilder.requiring");
    requireNonNullParam(extra, "extra", "StagedCommandBuilder.requiring");

    for (int i = 0; i < extra.length; i++) {
      requireNonNullParam(extra[i], "extra[" + i + "]", "StagedCommandBuilder.requiring");
    }

    m_requirements.add(requirement);
    m_requirements.addAll(Arrays.asList(extra));
    return m_needsExecutionView;
  }

  /**
   * Marks the command as requiring zero or more mechanisms. If only a single mechanism is required,
   * prefer a factory function like {@link Mechanism#run(Consumer)} or similar - it will
   * automatically require the mechanism, instead of it needing to be explicitly specified.
   *
   * @param requirements A collection of required mechanisms. May be empty, but cannot be null or
   *     contain null values.
   * @return A builder object that can be used to further configure the command.
   */
  public NeedsExecutionBuilderStage requiring(Collection<Mechanism> requirements) {
    throwIfAlreadyBuilt();

    requireNonNullParam(requirements, "requirements", "StagedCommandBuilder.requiring");
    int i = 0;
    for (var mechanism : requirements) {
      requireNonNullParam(mechanism, "requirements[" + i + "]", "StagedCommandBuilder.requiring");
      i++;
    }

    m_requirements.addAll(requirements);
    return m_needsExecutionView;
  }

  // Prevent builders from being mutated after command creation
  // Weird things could happen like changing requirements, priority level, or even the command
  // implementation itself if we didn't prohibit it.
  private void throwIfAlreadyBuilt() {
    if (m_builtCommand != null) {
      throw new IllegalStateException("Command builders cannot be reused");
    }
  }
}
