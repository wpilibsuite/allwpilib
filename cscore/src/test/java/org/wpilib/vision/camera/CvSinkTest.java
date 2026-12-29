// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.vision.camera;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Arrays;
import java.util.SplittableRandom;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import org.junit.jupiter.api.Test;
import org.opencv.core.CvType;
import org.opencv.core.Mat;
import org.opencv.core.MatOfByte;
import org.opencv.imgcodecs.Imgcodecs;
import org.wpilib.util.PixelFormat;

class CvSinkTest {
  @Test
  void preservesEncodedMjpegLengthWhenReusingBuffer() {
    try (var source = new CvSource("source", PixelFormat.MJPEG, 64, 64, 30);
        var sink = new CvSink("sink", PixelFormat.UNKNOWN)) {
      sink.setSource(source);
      var pixels = new Mat(64, 64, CvType.CV_8UC3);
      var encoded = new MatOfByte();
      try {
        byte[] noise = new byte[64 * 64 * 3];
        new SplittableRandom(42).nextBytes(noise);
        pixels.put(0, 0, noise);
        assertTrue(Imgcodecs.imencode(".jpg", pixels, encoded));
        assertTrue(encoded.total() > pixels.total());
        checkFrame(source, sink, encoded);

        Arrays.fill(noise, (byte) 0);
        pixels.put(0, 0, noise);
        assertTrue(Imgcodecs.imencode(".jpg", pixels, encoded));
        assertTrue(encoded.total() < pixels.total());
        checkFrame(source, sink, encoded);
      } finally {
        encoded.release();
        pixels.release();
      }
    }
  }

  private static void checkFrame(CvSource source, CvSink sink, MatOfByte encoded) {
    try (var executor = Executors.newSingleThreadScheduledExecutor()) {
      executor.scheduleAtFixedRate(
          () -> source.putFrame(encoded, PixelFormat.MJPEG, false), 0, 10, TimeUnit.MILLISECONDS);
      assertTrue(sink.grabFrameDirect(2.0) > 0);
    }
    var image = sink.getDirectMat();
    assertEquals(CvType.CV_8UC1, image.type());
    assertEquals(1, image.cols());
    assertEquals(encoded.total(), image.rows());
    byte[] bytes = new byte[image.rows()];
    image.get(0, 0, bytes);
    assertArrayEquals(encoded.toArray(), bytes);
  }
}
