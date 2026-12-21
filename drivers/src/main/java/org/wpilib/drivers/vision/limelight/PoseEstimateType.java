// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

/** Pose estimate algorithm (MegaTag1 or MegaTag2) and field coordinate origin. */
public enum PoseEstimateType {
  /** MegaTag1, WPILib blue-alliance-corner origin (botpose_wpiblue). */
  MT1_WPIBLUE,
  /** MegaTag1, WPILib red-alliance-corner origin (botpose_wpired). */
  MT1_WPIRED,
  /** MegaTag1, field-center origin (botpose). */
  MT1_CENTERED,
  /** MegaTag2, WPILib blue-alliance-corner origin (botpose_orb_wpiblue). */
  MT2_WPIBLUE,
  /** MegaTag2, WPILib red-alliance-corner origin (botpose_orb_wpired). */
  MT2_WPIRED,
  /** MegaTag2, field-center origin (botpose_orb). */
  MT2_CENTERED
}
