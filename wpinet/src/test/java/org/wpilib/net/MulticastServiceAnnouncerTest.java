// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.net;

import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.net.UnknownHostException;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.condition.EnabledOnOs;
import org.junit.jupiter.api.condition.OS;
import org.wpilib.util.WPIUtilJNI;

class MulticastServiceAnnouncerTest {
  @Test
  @EnabledOnOs({OS.LINUX, OS.MAC})
  void resolverReportsImmediateStartupFailure() {
    try (MulticastServiceResolver resolver = new MulticastServiceResolver("")) {
      assertFalse(resolver.tryStart());
    }
  }

  @Test
  void emptyText() throws InterruptedException, UnknownHostException {
    final String serviceName = "Foaksdfjasklfj";
    final String serviceType = "_wpinotxt._tcp";
    final int port = 12345;

    try (MulticastServiceAnnouncer announcer =
            new MulticastServiceAnnouncer(serviceName, serviceType, port);
        MulticastServiceResolver resolver = new MulticastServiceResolver(serviceType)) {
      assertTrue(announcer.hasImplementation() && resolver.hasImplementation());

      announcer.start();
      assertTrue(resolver.tryStart());
      assertTrue(resolver.tryStart(), "Starting an active resolver should succeed");

      // This smoke test accepts any response for the service type.
      assertFalse(WPIUtilJNI.waitForObjectTimeout(resolver.getEventHandle(), 30.0));
      assertTrue(resolver.getData().length > 0, "Expected at least one service entry");

      resolver.stop();
      announcer.stop();
    }
  }
}
