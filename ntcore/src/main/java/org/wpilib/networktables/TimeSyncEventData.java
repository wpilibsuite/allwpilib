// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.networktables;

/** NetworkTables time sync event data. */
public final class TimeSyncEventData {
  /** Source and freshness of the clock estimate. */
  public enum State {
    /** No estimate is available yet. */
    UNSYNCHRONIZED,
    /** This instance provides the reference clock. */
    SERVER,
    /** A legacy WebSocket exchange established the offset. */
    COARSE,
    /** Recent UDP exchanges are tracking the server clock. */
    TRACKING,
    /** The last model is being extrapolated after missed replies. */
    HOLDOVER,
    /** The previous estimate is unusable pending reacquisition. */
    STALE
  }

  /** Server time minus local time, in nanoseconds at snapshot time. */
  public final long serverTimeOffset;

  /** Half the measured network round trip, in nanoseconds. */
  public final long rtt2;

  /** Whether the offset is usable, including during brief holdover. */
  public final boolean valid;

  /** Source and freshness of the estimate. */
  public final State state;

  /** Age of the last accepted measurement in nanoseconds, or zero if none. */
  public final long sampleAge;

  /** Change in server time relative to local time, in parts per million. */
  public final double driftPpm;

  /** Estimated timing uncertainty in nanoseconds, not a guaranteed bound. */
  public final long uncertainty;

  /**
   * Constructs an offset-only snapshot.
   *
   * @param serverTimeOffset Offset in nanoseconds.
   * @param rtt2 Half the network round trip in nanoseconds.
   * @param valid Whether the offset is usable.
   */
  public TimeSyncEventData(long serverTimeOffset, long rtt2, boolean valid) {
    this(
        serverTimeOffset,
        rtt2,
        valid,
        (valid ? State.COARSE : State.UNSYNCHRONIZED).ordinal(),
        0,
        0,
        rtt2);
  }

  // Called from JNI. State ordinals match NT_TimeSyncState.
  TimeSyncEventData(
      long serverTimeOffset,
      long rtt2,
      boolean valid,
      int state,
      long sampleAge,
      double driftPpm,
      long uncertainty) {
    this.serverTimeOffset = serverTimeOffset;
    this.rtt2 = rtt2;
    this.valid = valid;
    this.state = State.values()[state];
    this.sampleAge = sampleAge;
    this.driftPpm = driftPpm;
    this.uncertainty = uncertainty;
  }
}
