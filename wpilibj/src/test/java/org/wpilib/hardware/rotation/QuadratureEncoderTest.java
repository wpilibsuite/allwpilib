// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.hardware.rotation;

import static org.junit.jupiter.api.Assertions.assertEquals;

import org.junit.jupiter.api.Test;
import org.wpilib.hardware.hal.HAL;
import org.wpilib.hardware.hal.QuadratureEncoderJNI;

class QuadratureEncoderTest {
  @Test
  void testDecodingScaleFactorUsesHal() {
    HAL.initialize();

    try (QuadratureEncoder x1 =
            new QuadratureEncoder(0, 1, false, QuadratureEncoder.EncodingType.X1);
        QuadratureEncoder x2 =
            new QuadratureEncoder(2, 3, false, QuadratureEncoder.EncodingType.X2);
        QuadratureEncoder x4 =
            new QuadratureEncoder(4, 5, false, QuadratureEncoder.EncodingType.X4)) {
      assertEquals(
          QuadratureEncoderJNI.getQuadratureEncoderDecodingScaleFactor(x1.m_encoder),
          x1.getDecodingScaleFactor());
      assertEquals(
          QuadratureEncoderJNI.getQuadratureEncoderDecodingScaleFactor(x2.m_encoder),
          x2.getDecodingScaleFactor());
      assertEquals(
          QuadratureEncoderJNI.getQuadratureEncoderDecodingScaleFactor(x4.m_encoder),
          x4.getDecodingScaleFactor());
    }
  }

  @Test
  void testSetRateWindow() {
    HAL.initialize();

    try (QuadratureEncoder encoder = new QuadratureEncoder(0, 1)) {
      encoder.setRateWindow(50);
    }
  }
}
