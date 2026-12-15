// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

/** Options for starting a NetworkTables client. */
public final class ClientOptions {
  /** Creates options with the default client settings. */
  public ClientOptions() {}

  /**
   * Require NT 4.2 and wait for UDP clock synchronization before sending values. By default, the
   * client can fall back to WebSocket synchronization on NT 4.0 or 4.1.
   */
  public boolean requireUdpTimeSync;
}
