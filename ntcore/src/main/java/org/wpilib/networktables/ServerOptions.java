// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

/** Options for starting a NetworkTables server. */
public final class ServerOptions {
  /** Creates options with the default server settings. */
  public ServerOptions() {}

  /** File used to store persistent topics. */
  public String persistFilename = "networktables.json";

  /** Address to listen on, or empty to listen on all addresses. */
  public String listenAddress = "";

  /** mDNS service name to advertise, or empty to disable advertising. */
  public String mdnsService = "";

  /** Server port for TCP and UDP. Set to zero to disable both listeners. */
  public int port = NetworkTableInstance.DEFAULT_PORT;

  /**
   * Disable the UDP time server and NT 4.2. Clients can still synchronize over WebSockets using NT
   * 4.0 or 4.1.
   */
  public boolean disableUdpTimeSync;
}
