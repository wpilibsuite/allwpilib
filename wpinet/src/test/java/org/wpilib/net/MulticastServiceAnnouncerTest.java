// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.net;

import static org.junit.jupiter.api.Assertions.assertTrue;

import java.net.UnknownHostException;
import org.junit.jupiter.api.Test;
import org.wpilib.util.WPIUtilJNI;

class MulticastServiceAnnouncerTest {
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
      resolver.start();

      long start = System.nanoTime();
      boolean found = false;
      while (!found) {
        double remaining = 30.0 - (System.nanoTime() - start) / 1.0e9;
        assertTrue(
            remaining > 0 && !WPIUtilJNI.waitForObjectTimeout(resolver.getEventHandle(), remaining),
            "Service was not discovered");
        for (ServiceData service : resolver.getData()) {
          if (serviceName.equals(service.getServiceName())) {
            found = true;
            break;
          }
        }
      }

      resolver.stop();
      announcer.stop();
    }
  }
}
