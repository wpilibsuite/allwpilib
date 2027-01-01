// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertInstanceOf;
import static org.junit.jupiter.api.Assertions.assertThrows;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;
import org.junit.jupiter.api.Nested;
import org.junit.jupiter.api.Test;

class SequentialGroupBuilderTest extends CommandTestBase {
  @Test
  void andThenSingle() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");

    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1).named("Seq");
    assertInstanceOf(SequentialGroup.class, sequence);
    assertEquals(List.of(c1), ((SequentialGroup) sequence).getCommands());
    assertEquals("Seq", sequence.name());
  }

  @Test
  void andThenMultiple() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");
    var c2 = Command.noRequirements(Coroutine::park).named("C2");

    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1, c2).named("Seq");

    assertInstanceOf(SequentialGroup.class, sequence);
    assertEquals(List.of(c1, c2), ((SequentialGroup) sequence).getCommands());
    assertEquals("Seq", sequence.name());
  }

  @Test
  void andThenRepeated() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");
    var c2 = Command.noRequirements(Coroutine::park).named("C2");

    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1).andThen(c2).named("Seq");

    assertInstanceOf(SequentialGroup.class, sequence);
    assertEquals(List.of(c1, c2), ((SequentialGroup) sequence).getCommands());
    assertEquals("Seq", sequence.name());
  }

  @Nested
  class WhenReusingBuilders {
    @Test
    void reusingBuilderDoesNotChangePreviouslyBuiltGroup() {
      var c1 = Command.noRequirements(Coroutine::park).named("C1");
      var c2 = Command.noRequirements(Coroutine::park).named("C2");

      var builder = new SequentialGroupBuilder();
      var first = builder.andThen(c1).withAutomaticName();
      var second = builder.andThen(c2).withAutomaticName();

      assertInstanceOf(SequentialGroup.class, first);
      assertInstanceOf(SequentialGroup.class, second);
      assertEquals(List.of(c1), ((SequentialGroup) first).getCommands());
      assertEquals(List.of(c1, c2), ((SequentialGroup) second).getCommands());
      assertEquals("C1", first.name());
      assertEquals("C1 -> C2", second.name());
    }

    @Test
    void reusingBuilderDoesNotChangePreviouslyBuiltEndCondition() {
      var firstEndCondition = new AtomicBoolean(false);
      var secondEndCondition = new AtomicBoolean(true);
      var c1 = Command.noRequirements(Coroutine::park).named("C1");
      var c2 = Command.noRequirements(Coroutine::park).named("C2");

      var builder = new SequentialGroupBuilder();
      var first = builder.andThen(c1).until(firstEndCondition::get).named("First");
      var second = builder.andThen(c2).until(secondEndCondition::get).named("Second");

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
  void andThenSingleNull() {
    var builder = new SequentialGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.andThen((Command) null));
  }

  @Test
  void andThenThenVarargNullArray() {
    var builder = new SequentialGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.andThen((Command[]) null));
  }

  @Test
  void andThenNullInVarargs() {
    var builder = new SequentialGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.andThen((Command) null));
  }

  @Test
  void untilReturnsParallelGroup() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");
    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1).until(() -> false).named("Seq");
    assertInstanceOf(ParallelGroup.class, sequence);
    assertEquals("Seq", sequence.name());
  }

  @Test
  void namedWithNull() {
    var builder = new SequentialGroupBuilder();
    assertThrows(NullPointerException.class, () -> builder.named(null));
  }

  @Test
  void automaticNameWithEmptyGroup() {
    var builder = new SequentialGroupBuilder();
    var sequence = builder.withAutomaticName();
    assertEquals("", sequence.name());
  }

  @Test
  void automaticNameWithOneCommand() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");
    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1).withAutomaticName();
    assertEquals("C1", sequence.name());
  }

  @Test
  void automaticNameWithMultipleCommands() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");
    var c2 = Command.noRequirements(Coroutine::park).named("C2");
    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1, c2).withAutomaticName();
    assertEquals("C1 -> C2", sequence.name());
  }

  @Test
  void automaticNameWithUntilCondition() {
    var c1 = Command.noRequirements(Coroutine::park).named("C1");
    var c2 = Command.noRequirements(Coroutine::park).named("C2");
    var builder = new SequentialGroupBuilder();
    var sequence = builder.andThen(c1, c2).until(() -> true).withAutomaticName();
    assertEquals("(C1 -> C2 | Until Condition)", sequence.name());
  }
}
