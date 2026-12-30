// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

/** Options for starting a NetworkTables client. */
public final class ClientOptions {
  /** Creates options with the default client settings. */
  public ClientOptions() {}

  /** Clock synchronization policy. */
  public TimeSyncMode timeSyncMode = TimeSyncMode.AUTO;

  /**
   * Synchronize clocks without publishing or subscribing to topics. The client reports its
   * connection locally, but the server omits it from its client list. Defaults to false.
   */
  public boolean timeSyncOnly = false;
}
