// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.command3;

import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.concurrent.atomic.AtomicBoolean;
import java.util.function.Consumer;
import org.junit.jupiter.api.Test;
import org.wpilib.annotation.NoDiscard;

class MechanismTest extends CommandTestBase {
  @Test
  @SuppressWarnings(NoDiscard.SUPPRESSION_KEY) // `cmd` is unused
  void runRepeatedlyCallsRun() {
    AtomicBoolean runCalled = new AtomicBoolean(false);

    var mech = new DummyMechanism("mech", m_scheduler) {
      @Override
      public NeedsNameBuilderStage run(Consumer<Coroutine> commandBody) {
        runCalled.set(true);
        return super.run(commandBody);
      }
    };

    var cmd = mech.runRepeatedly(() -> {}).named("Command");
    assertTrue(runCalled.get(), "mech.runRepeatedly() must delegate to mech.run()");
  }
}
