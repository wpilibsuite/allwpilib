// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** Rewind buffer state. */
public class RewindData {
  /** Creates an empty RewindData. */
  public RewindData() {}

  /** True if rewind recording is enabled. */
  public boolean enabled;

  /** Duration currently stored in the rewind buffer in seconds. */
  public double storedSeconds;

  /** Number of frames stored in the rewind buffer. */
  public long frameCount;

  /** Fraction of rewind buffer capacity used (0-1). */
  public double bufferUsage;

  /** True while a rewind capture is being written to disk. */
  public boolean flushing;

  /** Main-thread latency penalty in microseconds. */
  public int latencyPenaltyMicros;
}
