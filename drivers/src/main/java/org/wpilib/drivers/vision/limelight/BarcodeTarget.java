// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** A barcode/QR code target. */
public class BarcodeTarget extends LimelightTarget {
  /** Creates an empty BarcodeTarget. */
  public BarcodeTarget() {}

  /** Barcode family (e.g. "QRCODE") */
  public String family = "";

  /** Decoded barcode data string. */
  public String data = "";
}
