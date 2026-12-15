// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

/** Client clock synchronization policy. */
public enum TimeSyncMode {
  // Ordinals match NT_TimeSyncMode in ntcore_c.h.

  /**
   * Prefer UDP. Use WebSocket RTT if the server does not offer TSP v2 or initial UDP
   * synchronization fails. Never switch after UDP lock.
   */
  AUTO,
  /**
   * Connect only to servers offering TSP v2 and wait for UDP clock synchronization before sending
   * values.
   */
  REQUIRE_UDP,
  /** Use WebSocket RTT only, even if the server offers UDP. */
  WEBSOCKET
}
