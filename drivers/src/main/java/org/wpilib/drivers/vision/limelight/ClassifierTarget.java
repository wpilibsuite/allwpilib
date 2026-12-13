// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** A neural classifier result. */
public class ClassifierTarget {
  /** Creates an empty ClassifierTarget. */
  public ClassifierTarget() {}

  /** Class index from the class list. */
  public int classId = -1;

  /** Human-readable class name. */
  public String className = "";

  /** Classification confidence (0-1). */
  public double confidence;
}
