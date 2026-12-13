// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** An OCR (text recognition) result. */
public class OCRTarget {
  /** Creates an empty OCRTarget. */
  public OCRTarget() {}

  /** True if the OCR reading is valid. */
  public boolean valid;

  /** Configured OCR region ID. */
  public int regionId = -1;

  /** Recognized text. */
  public String text = "";

  /** Recognition confidence (0-1). */
  public double confidence;

  /** Parsed numeric value when {@link #hasNumericValue} is true. */
  public double numericValue;

  /** True if {@link #numericValue} was parsed from {@link #text}. */
  public boolean hasNumericValue;

  /** Number of recognized digits. */
  public int digitCount;

  /** Recognized unit string. */
  public String unit = "";

  /** True if the OCR region is configured as a counter. */
  public boolean isCounter;

  /** Counter rate per minute. */
  public double ratePerMin;

  /** Numeric alarm state. */
  public int alarmState;

  /** Human-readable alarm state. */
  public String alarmString = "";

  /** Bounding box [x, y, width, height] in pixels. */
  public double[] boundingBox = Limelight.EMPTY;

  /** OCR processing time in milliseconds. */
  public double processingTimeMillis;
}
