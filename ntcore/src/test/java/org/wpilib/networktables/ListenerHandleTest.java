// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.EnumSet;
import org.junit.jupiter.api.Test;

class ListenerHandleTest {
  @Test
  void staleCleanupDoesNotRemoveReusedListener() {
    var prefixes = new String[] {"/"};
    var kinds = EnumSet.of(NetworkTableEvent.Kind.PUBLISH);
    var original = NetworkTableInstance.create();
    NetworkTableListenerPoller stalePoller;
    int staleListener;
    try (original) {
      stalePoller = new NetworkTableListenerPoller(original);
      staleListener = stalePoller.addListener(prefixes, kinds);
      assertNotEquals(0, staleListener);
    }

    // Local publications queue events synchronously, without a callback thread.
    try (var replacement = NetworkTableInstance.create();
        var poller = new NetworkTableListenerPoller(replacement)) {
      int listener = poller.addListener(prefixes, kinds);
      assertEquals(stalePoller.getHandle(), poller.getHandle());
      assertEquals(staleListener, listener);

      // NetworkTableListener.close() delegates to the original instance.
      original.removeListener(staleListener);
      stalePoller.removeListener(staleListener);
      stalePoller.close();

      assertTrue(replacement.getEntry("/first").setDouble(1.0));
      var events = poller.readQueue();
      assertEquals(1, events.length);
      assertEquals(listener, events[0].listener);
      assertEquals("/first", events[0].topicInfo.name);

      poller.removeListener(listener);
      assertTrue(replacement.getEntry("/second").setDouble(2.0));
      assertEquals(0, poller.readQueue().length);
    }
  }
}
