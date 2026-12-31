// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.vision.camera.raw;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNotNull;
import static org.junit.jupiter.api.Assertions.assertNotSame;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertSame;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;
import org.wpilib.util.PixelFormat;
import org.wpilib.util.RawFrame;
import org.wpilib.util.WPIUtilJNI;

class RawSinkTest {
  @Test
  void timeoutBeforeFirstFrameLeavesBufferUnset() {
    try (var source = new RawSource("source", PixelFormat.Y16, 4, 2, 30);
        var sink = new RawSink("sink");
        var frame = new RawFrame()) {
      sink.setSource(source);
      assertEquals(0, sink.grabFrame(frame, 0.0));
      assertNull(frame.getData());
      assertEquals(0, frame.getSize());
    }
  }

  @Test
  void zeroTimestampDoesNotHideNextFrameBuffer() {
    try (var source = new RawSource("source", PixelFormat.Y16, 2, 2, 30);
        var sink = new RawSink("sink");
        var frame = new RawFrame()) {
      sink.setSource(source);
      WPIUtilJNI.enableMockTime();
      try {
        WPIUtilJNI.setMockTime(0);
        source.putFrame(ByteBuffer.allocateDirect(8), 2, 2, 4, PixelFormat.Y16);
        assertEquals(0, source.getLastFrameTime());
        assertEquals(0, sink.grabFrameNoTimeout(frame));
        assertNull(frame.getData());
      } finally {
        WPIUtilJNI.disableMockTime();
      }

      // A successful grab of the same size must expose the native buffer to Java.
      grabFrame(source, sink, frame, 2, true);
      assertNotNull(frame.getData());
      assertEquals(8, frame.getSize());
      assertEquals(1234, frame.getData().order(ByteOrder.LITTLE_ENDIAN).getShort(0));
    }
  }

  @ParameterizedTest
  @ValueSource(booleans = {true, false})
  void preservesCallerBufferAcrossFrameSizes(boolean useTimeout) {
    try (var source = new RawSource("source", PixelFormat.Y16, 4, 2, 30);
        var sink = new RawSink("sink");
        var frame = new RawFrame()) {
      sink.setSource(source);
      var buffer = ByteBuffer.allocateDirect(16).order(ByteOrder.LITTLE_ENDIAN);
      frame.setData(buffer, 0, 0, 0, PixelFormat.UNKNOWN);
      for (int width : new int[] {4, 2, 4}) {
        grabFrame(source, sink, frame, width, useTimeout);
        assertSame(buffer, frame.getData());
        assertEquals(ByteOrder.LITTLE_ENDIAN, frame.getData().order());
        assertEquals(1234, frame.getData().getShort(0));
        assertEquals(width * 2 * Short.BYTES, frame.getSize());
      }

      // Only a frame larger than the original allocation needs a new buffer.
      grabFrame(source, sink, frame, 8, useTimeout);
      assertNotSame(buffer, frame.getData());
      assertEquals(32, frame.getSize());
    }
  }

  private static void grabFrame(
      RawSource source, RawSink sink, RawFrame frame, int width, boolean useTimeout) {
    int stride = width * Short.BYTES;
    var data = ByteBuffer.allocateDirect(stride * 2).order(ByteOrder.LITTLE_ENDIAN);
    data.putShort(0, (short) 1234);
    frame.setInfo(0, 0, 0, PixelFormat.UNKNOWN);
    source.putFrame(data, width, 2, stride, PixelFormat.Y16);
    try (var executor = Executors.newSingleThreadScheduledExecutor()) {
      executor.scheduleAtFixedRate(
          () -> source.putFrame(data, width, 2, stride, PixelFormat.Y16),
          0,
          10,
          TimeUnit.MILLISECONDS);
      assertTrue((useTimeout ? sink.grabFrame(frame, 2.0) : sink.grabFrameNoTimeout(frame)) > 0);
    }
  }
}
