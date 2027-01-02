// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Set;
import java.util.concurrent.atomic.AtomicBoolean;
import org.junit.jupiter.api.Nested;
import org.junit.jupiter.api.Test;

class ParallelGroupBuilderTest extends CommandTestBase {
  @Test
  void optionalVarargNullArray() {
    var builder = new ParallelGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.optional((Command[]) null));
  }

  @Test
  void optionalNullInVarargs() {
    var builder = new ParallelGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.optional((Command) null));
  }

  @Test
  void optionalPopulatesOptionalOnly() {
    var a = Command.noRequirements(Coroutine::park).named("A");
    var b = Command.noRequirements(Coroutine::park).named("B");

    var group = new ParallelGroupBuilder().optional(a, b).withAutomaticName();

    assertEquals(Set.of(a, b), group.getOptionalCommands());
    assertTrue(group.getRequiredCommands().isEmpty());
    assertEquals("(A | B)", group.name());
  }

  @Test
  void requiringVarargNullArray() {
    var builder = new ParallelGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.requiring((Command[]) null));
  }

  @Test
  void requiringNullInVarargs() {
    var builder = new ParallelGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.requiring((Command) null));
  }

  @Test
  void requiringPopulatesRequiredOnly() {
    var a = Command.noRequirements(Coroutine::park).named("A");
    var b = Command.noRequirements(Coroutine::park).named("B");

    var group = new ParallelGroupBuilder().requiring(a, b).withAutomaticName();

    assertEquals(Set.of(a, b), group.getRequiredCommands());
    assertTrue(group.getOptionalCommands().isEmpty());
    assertEquals("(A & B)", group.name());
  }

  @Test
  void mixedRequiredAndOptional() {
    var reqA = Command.noRequirements(Coroutine::park).named("ReqA");
    var reqB = Command.noRequirements(Coroutine::park).named("ReqB");
    var optX = Command.noRequirements(Coroutine::park).named("OptX");
    var optY = Command.noRequirements(Coroutine::park).named("OptY");

    var group =
        new ParallelGroupBuilder().requiring(reqA, reqB).optional(optX, optY).withAutomaticName();

    assertEquals(Set.of(reqA, reqB), group.getRequiredCommands());
    assertEquals(Set.of(optX, optY), group.getOptionalCommands());
    assertEquals("[(ReqA & ReqB) * (OptX | OptY)]", group.name());
  }

  @Nested
  class WhenReusingBuilders {
    @Test
    void reusingBuilderDoesNotChangePreviouslyBuiltGroup() {
      final var requiredA = Command.noRequirements(Coroutine::park).named("RequiredA");
      final var requiredB = Command.noRequirements(Coroutine::park).named("RequiredB");
      final var optionalA = Command.noRequirements(Coroutine::park).named("OptionalA");
      final var optionalB = Command.noRequirements(Coroutine::park).named("OptionalB");

      final var builder = new ParallelGroupBuilder();
      final var first = builder.requiring(requiredA).optional(optionalA).withAutomaticName();
      final var second = builder.requiring(requiredB).optional(optionalB).withAutomaticName();

      assertEquals(Set.of(requiredA), first.getRequiredCommands());
      assertEquals(Set.of(optionalA), first.getOptionalCommands());
      assertEquals("[(RequiredA) * (OptionalA)]", first.name());
      assertEquals(Set.of(requiredA, requiredB), second.getRequiredCommands());
      assertEquals(Set.of(optionalA, optionalB), second.getOptionalCommands());
      assertEquals("[(RequiredA & RequiredB) * (OptionalA | OptionalB)]", second.name());
    }

    @Test
    void reusingBuilderDoesNotChangePreviouslyBuiltEndCondition() {
      final var firstEndCondition = new AtomicBoolean(false);
      final var secondEndCondition = new AtomicBoolean(true);
      final var firstChild = Command.noRequirements(Coroutine::park).named("First Child");
      final var secondChild = Command.noRequirements(Coroutine::park).named("Second Child");

      final var builder = new ParallelGroupBuilder();
      final var first = builder.requiring(firstChild).until(firstEndCondition::get).named("First");
      final var second =
          builder.requiring(secondChild).until(secondEndCondition::get).named("Second");

      assertEquals("First", first.name());
      assertEquals("Second", second.name());

      m_scheduler.schedule(first);
      for (int i = 0; i < 3; i++) {
        m_scheduler.run();
      }
      assertTrue(m_scheduler.isRunning(first));

      firstEndCondition.set(true);
      for (int i = 0; i < 3; i++) {
        m_scheduler.run();
      }
      assertFalse(m_scheduler.isRunning(first));

      firstEndCondition.set(false);
      secondEndCondition.set(false);
      m_scheduler.schedule(second);
      for (int i = 0; i < 3; i++) {
        m_scheduler.run();
      }
      assertTrue(m_scheduler.isRunning(second));

      secondEndCondition.set(true);
      for (int i = 0; i < 3; i++) {
        m_scheduler.run();
      }
      assertFalse(m_scheduler.isRunning(second));
    }
  }

  @Test
  void namedWithNull() {
    var builder = new ParallelGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.named(null));
  }

  @Test
  void automaticNameWithUntil() {
    var a = Command.noRequirements(Coroutine::park).named("A");
    var b = Command.noRequirements(Coroutine::park).named("B");

    var group = new ParallelGroupBuilder().requiring(a, b).until(() -> false).withAutomaticName();
    assertEquals("((A & B) | Until Condition)", group.name());
  }
}
