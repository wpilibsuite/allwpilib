// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** A neural detector target. */
public class DetectorTarget extends LimelightTarget {
  /** Creates an empty DetectorTarget. */
  public DetectorTarget() {}

  /** Class index from the class list. */
  public int classId = -1;

  /** Human-readable class name. */
  public String className = "";

  /** Detection confidence (0-1). */
  public double confidence;

  /** Tracking ID for object counting pipelines. -1 means no tracking */
  public int trackId = -1;
}
